# UI translations

The source language is English. UI strings are wrapped in `_()` and extracted
with gettext; the application loads standard wxWidgets catalogs (`wxstd`) and
the `litrealm` domain at startup.

Catalog layout expected by `wxFileTranslationsLoader`:

```
assets/i18n/<lang>/LC_MESSAGES/litrealm.mo
```

`<lang>` is a canonical language code such as `ru`, `de` or `pt_BR`.

## Adding a language

1. Update the template:

   ```sh
   scripts/update-translations.sh pot
   ```

2. Create a catalog (example for Russian):

   ```sh
   msginit --input=assets/i18n/litrealm.pot \
           --locale=ru \
           --output-file=assets/i18n/ru/LC_MESSAGES/litrealm.po
   ```

3. Translate the strings in the `.po` file and build the binary catalog:

   ```sh
   scripts/update-translations.sh build
   ```

   The CMake `LitRealm` target also compiles every `.po` to `.mo` after the
   build, if `msgfmt` is available.

4. Select the language with the `ui/language` setting (empty means the system
   language). The setting is available in the Settings dialog.

`.mo` files are generated and ignored by git. Commit the `.po` files instead.
