#pragma once

#include <condition_variable>
#include <exception>
#include <memory>
#include <mutex>
#include <unordered_map>

namespace litrealm::opds
{
    // Coalesces concurrent expensive computations for the same Key so N simultaneous requests
    // execute `compute()` only once and share the resulting immutable `std::shared_ptr<const Value>`.
    template <typename Key, typename Value, typename Hash = std::hash<Key>>
    class single_flight
    {
    public:
        template <typename Fn>
        std::shared_ptr<const Value> execute(const Key& key, Fn&& compute)
        {
            std::shared_ptr<call_state> state;
            bool                        is_leader = false;

            {
                std::lock_guard lock{m_mutex};
                auto            it = m_inflight.find(key);
                if (it != m_inflight.end())
                {
                    state = it->second;
                }
                else
                {
                    state     = std::make_shared<call_state>();
                    is_leader = true;
                    m_inflight.emplace(key, state);
                }
            }

            if (!is_leader)
            {
                std::unique_lock lock{state->mutex};
                state->cv.wait(lock, [&] { return state->done; });
                if (state->error)
                {
                    std::rethrow_exception(state->error);
                }
                return state->result;
            }

            struct cleanup_guard
            {
                single_flight*              owner;
                const Key*                  key;
                std::shared_ptr<call_state> state;

                ~cleanup_guard()
                {
                    {
                        std::lock_guard lock{owner->m_mutex};
                        owner->m_inflight.erase(*key);
                    }
                    {
                        std::lock_guard lock{state->mutex};
                        state->done = true;
                    }
                    state->cv.notify_all();
                }
            } guard{this, &key, state};

            try
            {
                state->result = compute();
            }
            catch (...)
            {
                state->error = std::current_exception();
                throw;
            }
            return state->result;
        }

    private:
        struct call_state
        {
            std::mutex                   mutex;
            std::condition_variable      cv;
            bool                         done{};
            std::shared_ptr<const Value> result;
            std::exception_ptr           error;
        };

        std::mutex                                               m_mutex;
        std::unordered_map<Key, std::shared_ptr<call_state>, Hash> m_inflight;
    };
}
