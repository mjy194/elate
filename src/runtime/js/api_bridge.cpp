#include "api_bridge.hpp"

#include <map>
#include <stdexcept>
#include <utility>

namespace elt::js {

    namespace {
        // Only the dispatcher crosses the bridge. The listener set and tokens live in JS.
        constexpr auto event_factory = R"js(
            ({check}) => {
                const listeners = new Set()
                const channel = Object.freeze({
                    subscribe(handler) {
                        if (!check()) throw new Error('api_unavailable: native event unavailable')
                        if (typeof handler !== 'function') throw new TypeError('expected an event handler')
                        const entry = {handler}
                        listeners.add(entry)
                        return { unsubscribe() { listeners.delete(entry); entry.handler = null } }
                    }
                })
                function dispatch(payload) {
                    for (const entry of [...listeners]) {
                        if (!listeners.has(entry)) continue
                        if (!check()) break
                        const handler = entry.handler
                        handler(payload)
                    }
                }
                return {channel, dispatch}
            }
        )js";
    }  // namespace

    void detail::event_link::close() noexcept {
        _source.reset();
        _sink.close();
        _dispatch.reset();
    }

    void detail::event_links::disconnect() noexcept {
        for (auto &weak : _links)
            if (auto link = weak.lock())
                link->close();
        _links.clear();
    }

    struct api_bridge::state {
            std::weak_ptr<api_object::anchor> _api;
            std::weak_ptr<node> _root;
            detail::event_links _events;

            ~state() {
                _events.disconnect();
            }
    };

    struct api_bridge::node {
            struct method {
                    std::string _name;
                    int _arity{};
                    std::function<value(context &, void *, args)> _invoke;
                    bool _getter{};
                    std::weak_ptr<state> _state;
            };

            std::string _name;
            std::map<std::string, std::unique_ptr<node>, std::less<>> _children;
            std::map<std::string, method, std::less<>> _methods;

            struct event_entry {
                    std::weak_ptr<state> _state;
                    binding::connector _connect;
                    std::shared_ptr<detail::event_link> _link;
            };

            std::map<std::string, event_entry, std::less<>> _events;
    };

    api_bridge::registration::~registration() = default;

    api_bridge::api_bridge(context &ctx) : _ctx(ctx), _root(std::make_shared<node>()) {}

    api_bridge::api_bridge(context &ctx, core::event_queue &events) : api_bridge(ctx) {
        _poster = events.poster();
    }

    api_bridge::~api_bridge() = default;

    void api_bridge::binding::validate(std::string_view name) const {
        if (!_state || _state->_root.expired() || _state->_api.expired())
            throw std::logic_error("native API binding is empty");
        if (_owner->_installed)
            throw std::logic_error("native API registrations are closed after install");
        if (name.empty() || name.find('\0') != name.npos || _target->_children.contains(name) ||
            _target->_methods.contains(name) || _target->_events.contains(name))
            throw std::invalid_argument("invalid or duplicate native API member name");
    }

    api_bridge::binding &api_bridge::binding::add_event(std::string_view name, connector connect) {
        validate(name);
        if (!_owner->_poster)
            throw std::logic_error("native events require the UI event queue");
        _target->_events.emplace(std::string(name), node::event_entry{_state, std::move(connect), {}});
        return *this;
    }

    api_bridge::binding &api_bridge::binding::method(std::string_view name, int arity, api_method method) {
        validate(name);
        if (!method._invoke || arity < 0)
            throw std::invalid_argument("invalid native API method descriptor");
        _target->_methods.emplace(std::string(name), node::method{std::string(name), arity, std::move(method._invoke),
                                                                  method._getter, _state});
        return *this;
    }

    api_bridge::registration api_bridge::binding::release() {
        if (!_state)
            throw std::logic_error("native API binding is empty");
        auto state = std::exchange(_state, {});
        _owner = nullptr;
        _target = nullptr;
        return registration(std::move(state));
    }

    api_bridge::node &api_bridge::ensure_object(node &parent, std::string_view name) {
        if (name.empty() || name.find('\0') != name.npos)
            throw std::invalid_argument("native API object name cannot be empty");
        if (parent._methods.contains(name) || parent._events.contains(name))
            throw std::invalid_argument("duplicate native API member name");
        auto [it, inserted] = parent._children.try_emplace(std::string(name));
        if (inserted) {
            it->second = std::make_unique<node>();
            it->second->_name = name;
        }
        return *it->second;
    }

    api_bridge::binding api_bridge::bind(std::string_view object_name, api_object &object) {
        const std::string_view path[]{object_name};
        return bind(path, object);
    }

    api_bridge::binding api_bridge::bind(std::span<const std::string_view> object_path, api_object &object) {
        if (_installed)
            throw std::logic_error("native API registrations are closed after install");
        if (object_path.empty())
            throw std::invalid_argument("native API object path cannot be empty");
        node *parent = _root.get();
        for (const auto part : object_path.first(object_path.size() - 1))
            parent = &ensure_object(*parent, part);
        auto &target = ensure_object(*parent, object_path.back());
        auto token = std::make_shared<state>();
        token->_api = object.lifetime_anchor();
        token->_root = _root;
        return binding(*this, target, std::move(token));
    }

    value api_bridge::build(node &entry) {
        auto result = _ctx.object();
        for (auto &[name, child] : entry._children)
            _ctx.set(result.view(), name.c_str(), build(*child));
        for (auto &[name, event] : entry._events) {
            if (!_event_factory)
                _event_factory.emplace(_ctx.evaluate_value(event_factory));
            auto link = std::make_shared<detail::event_link>();
            auto guard = _ctx.object();
            _ctx.define(guard.view(), "check", 0, [weak = std::weak_ptr(link), &ctx = _ctx](args) {
                auto live = weak.lock();
                return ctx.boolean(live && live->_source);
            });
            auto pair = _ctx.invoke(_event_factory->view(), guard.view());
            _ctx.set(result.view(), name.c_str(), _ctx.get(pair.view(), "channel"));
            auto active = event._state.lock();
            auto api = active ? active->_api.lock() : nullptr;
            if (!api || !api->_object)
                continue;
            link->_dispatch.emplace(_ctx.get(pair.view(), "dispatch"));
            active->_events._links.push_back(link);
            api->_events._links.push_back(link);
            event._connect(_ctx, *_poster, link);
            event._link = std::move(link);
        }
        for (auto &[name, method] : entry._methods) {
            const auto weak = method._state;
            const auto invoke = method._invoke;
            auto callback = [&ctx = _ctx, weak, invoke](args input) {
                const auto active = weak.lock();
                const auto api = active ? active->_api.lock() : nullptr;
                if (!active || active->_root.expired() || !api || !api->_object)
                    throw std::runtime_error("api_unavailable: native API has been unregistered");
                return invoke(ctx, api->_object, input);
            };
            if (method._getter)
                _ctx.define_getter(result.view(), name.c_str(), std::move(callback));
            else
                _ctx.define(result.view(), name.c_str(), method._arity, std::move(callback));
        }
        return result;
    }

    void api_bridge::install() {
        if (_installed)
            throw std::logic_error("native API bridge is already installed");
        auto global = _ctx.global();
        for (auto &[name, child] : _root->_children)
            _ctx.set(global.view(), name.c_str(), build(*child));
        _installed = true;
        _event_factory.reset();
    }

}  // namespace elt::js
