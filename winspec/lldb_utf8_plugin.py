import lldb


def decode_utf8(process, address, size=None):
    if not address:
        return "NULL"
    error = lldb.SBError()

    def bytes_to_utf8(raw: bytes) -> str:
        try:
            return 'u8"' + raw.decode("utf-8") + '"'
        except UnicodeDecodeError:
            return '"' + raw.decode("latin-1", errors="replace") + '"'

    if size is None:
        result = process.ReadCStringFromMemory(address, 4096, error)
        if not error.Success():
            return None
        if isinstance(result, bytes):
            return bytes_to_utf8(result)
        elif isinstance(result, str):
            try:
                return 'u8"' + result.encode("latin-1").decode("utf-8") + '"'
            except (UnicodeDecodeError, UnicodeEncodeError):
                return 'u8"' + result + '"'
        return None
    else:
        if size == 0:
            return 'u8""'
        raw = process.ReadMemory(address, size, error)
        if not error.Success():
            return None
        return bytes_to_utf8(raw)


def get_msvc_string_data(valobj):
    pair = valobj.GetChildMemberWithName("_Mypair")
    val2 = pair.GetChildMemberWithName("_Myval2")
    size = val2.GetChildMemberWithName("_Mysize").GetValueAsUnsigned(0)
    res  = val2.GetChildMemberWithName("_Myres").GetValueAsUnsigned(0)
    bx   = val2.GetChildMemberWithName("_Bx")
    if res >= 16:
        addr = bx.GetChildMemberWithName("_Ptr").GetValueAsUnsigned(0)
    else:
        addr = bx.GetChildMemberWithName("_Buf").GetLoadAddress()
    return addr, size


def utf8_summary_provider(valobj, internal_dict):
    raw = valobj.GetNonSyntheticValue()
    t = raw.GetType()
    if t.IsReferenceType():
        raw = raw.Dereference()
        t = raw.GetType()

    canonical = t.GetUnqualifiedType()
    type_name = canonical.GetName() or ""
    process = raw.GetProcess()

    try:
        # --- char* / const char* ---
        if canonical.IsPointerType():
            pointee = canonical.GetPointeeType().GetUnqualifiedType().GetName() or ""
            if "char" in pointee and "wchar" not in pointee:
                addr = raw.GetValueAsUnsigned(0)
                return decode_utf8(process, addr)

        # --- char[] ---
        if canonical.IsArrayType():
            elem = canonical.GetArrayElementType().GetUnqualifiedType().GetName() or ""
            if "char" in elem and "wchar" not in elem:
                addr = raw.GetLoadAddress()
                return decode_utf8(process, addr)

        # --- std::string_view ---
        if "string_view" in type_name:
            data_obj = raw.GetChildMemberWithName("_Mydata")
            if not data_obj.IsValid():
                data_obj = raw.GetChildMemberWithName("_Data")
            size_obj = raw.GetChildMemberWithName("_Mysize")
            if not size_obj.IsValid():
                size_obj = raw.GetChildMemberWithName("_Size")
            addr = data_obj.GetValueAsUnsigned(0)
            size = size_obj.GetValueAsUnsigned(0)
            return decode_utf8(process, addr, size)

        # --- std::string ---
        # Фильтр применяем ТОЛЬКО здесь: пропускаем вызов от JetBrains-синтетика
        # (у него первый ребёнок называется [size], [capacity] и т.д.)
        if "basic_string" in type_name or (
                "string" in type_name and "view" not in type_name):
            first = raw.GetChildAtIndex(0)
            if first.IsValid() and (first.GetName() or "").startswith("["):
                # Это JetBrains-синтетик — пропускаем, чтобы не ломать дерево
                return None
            addr, size = get_msvc_string_data(raw)
            return decode_utf8(process, addr, size)

    except Exception as e:
        return f"<utf8 error: {e}>"

    return None


def __lldb_init_module(debugger, internal_dict):
    module_name = __name__
    ci = debugger.GetCommandInterpreter()
    result = lldb.SBCommandReturnObject()

    # Удаляем встроенные конкурирующие summaries
    for cmd in [
        'type summary delete "char *"',
        'type summary delete "const char *"',
    ]:
        ci.HandleCommand(cmd, result)

    patterns = [
        r"^char \*$",
        r"^const char \*$",
        r"^char \[[0-9]+\]$",
        r"^std::basic_string<char,.*>$",
        r"^std::basic_string_view<char,.*>$",
    ]

    for category_name in ("utf8", "default"):
        cat = (debugger.CreateCategory(category_name)
               if category_name == "utf8"
               else debugger.GetCategory(category_name))
        cat.SetEnabled(True)
        for p in patterns:
            summary = lldb.SBTypeSummary.CreateWithFunctionName(
                f"{module_name}.utf8_summary_provider",
                lldb.eTypeOptionNone
            )
            cat.AddTypeSummary(lldb.SBTypeNameSpecifier(p, True), summary)

    print(f"[{module_name}] registered.")
