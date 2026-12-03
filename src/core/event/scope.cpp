#include <elt/core/event/scope.hpp>
#include <limits>
#include <map>
#include <stdexcept>
#include <unordered_map>
#include <vector>

namespace elt::core {
    namespace event_detail {

        using erased_handler = std::function<void(const void *)>;
        using handler_map = std::map<std::uint64_t, std::shared_ptr<erased_handler>>;

        struct scope_state {
                bool _open{true};
                std::uint64_t _last_id{};
                std::unordered_map<std::type_index, handler_map> _handlers;
        };

    }  // namespace event_detail

    subscription::subscription(const std::shared_ptr<event_detail::scope_state> &state, std::type_index type,
                               std::uint64_t id)
        : _state(state), _type(type), _id(id) {}

    subscription::subscription(subscription &&other) noexcept
        : _state(std::move(other._state)), _type(other._type), _id(std::exchange(other._id, 0)) {}

    subscription &subscription::operator=(subscription &&other) noexcept {
        if (this != &other) {
            reset();
            _state = std::move(other._state);
            _type = other._type;
            _id = std::exchange(other._id, 0);
        }
        return *this;
    }

    subscription::operator bool() const noexcept {
        const auto state = _state.lock();
        return _id && state && state->_open;
    }

    void subscription::reset() noexcept {
        const auto id = std::exchange(_id, 0);
        const auto state = _state.lock();
        _state.reset();
        if (!id || !state || !state->_open)
            return;
        const auto bucket = state->_handlers.find(_type);
        if (bucket == state->_handlers.end())
            return;
        // Defer destruction of the capture until after the tables are stable.
        auto removed = bucket->second.extract(id);
        if (bucket->second.empty())
            state->_handlers.erase(bucket);
    }

    subscription event_target::listen(std::type_index type, std::function<void(const void *)> handler) const {
        const auto state = _state.lock();
        if (!state || !state->_open)
            return {};
        if (state->_last_id == std::numeric_limits<std::uint64_t>::max())
            throw std::overflow_error("event subscription ID space exhausted");
        auto callback = std::make_shared<event_detail::erased_handler>(std::move(handler));
        const auto id = ++state->_last_id;
        state->_handlers[type].emplace(id, std::move(callback));
        return subscription(state, type, id);
    }

    std::size_t event_target::dispatch(std::type_index type, const void *payload) const {
        const auto state = _state.lock();
        if (!state || !state->_open)
            return 0;
        std::vector<std::uint64_t> snapshot;
        {
            const auto bucket = state->_handlers.find(type);
            if (bucket == state->_handlers.end())
                return 0;
            snapshot.reserve(bucket->second.size());
            for (const auto &[id, handler] : bucket->second)
                snapshot.push_back(id);
        }
        std::size_t delivered = 0;
        for (const auto id : snapshot) {
            if (!state->_open)
                break;
            const auto bucket = state->_handlers.find(type);
            if (bucket == state->_handlers.end())
                break;
            const auto entry = bucket->second.find(id);
            if (entry == bucket->second.end())
                continue;
            // Hold only the callback currently on the stack; it may unsubscribe
            // itself, destroy the source, or remove other receivers.
            const auto callback = entry->second;
            (*callback)(payload);
            ++delivered;
        }
        return delivered;
    }

    event_scope::event_scope() : _state(std::make_shared<event_detail::scope_state>()) {}

    event_scope::~event_scope() {
        close();
    }

    void event_scope::close() noexcept {
        if (!_state || !_state->_open)
            return;
        _state->_open = false;
        auto state = std::move(_state);
        auto removed = std::move(state->_handlers);
    }

}  // namespace elt::core
