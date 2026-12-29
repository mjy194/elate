#pragma once

#include <elt/core/event/queue.hpp>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <type_traits>
#include <vector>

#include "engine.hpp"

namespace elt::js {

    namespace detail {
        struct event_link {
                core::event_scope _sink;
                core::subscription _source, _receiver;
                std::optional<value> _dispatch;
                void close() noexcept;
        };

        struct event_links {
                std::vector<std::weak_ptr<event_link>> _links;
                void disconnect() noexcept;
        };
    }  // namespace detail

    struct api_method {
            std::string_view _name;
            int _arity{};
            std::function<value(context &, void *, args)> _invoke;
            bool _getter{};
    };

    class api_object {
        public:
            struct anchor {
                    api_object *_object{};
                    detail::event_links _events{};
            };

            api_object() : _anchor(std::make_shared<anchor>(anchor{this})) {}

            virtual ~api_object() {
                _anchor->_object = nullptr;
                _anchor->_events.disconnect();
            }

            api_object(const api_object &) = delete;
            api_object &operator=(const api_object &) = delete;

            std::weak_ptr<anchor> lifetime_anchor() const noexcept {
                return _anchor;
            }

        private:
            std::shared_ptr<anchor> _anchor;
    };

    class api_bridge final {
        private:
            struct state;
            struct node;

        public:
            class registration;

            class binding final {
                public:
                    binding() = default;

                    binding &method(std::string_view name, int arity, api_method method);

                    template <class api_t>
                    binding &method(std::string_view name, value (api_t::*method)(context &, args), int arity = 0) {
                        static_assert(std::is_base_of_v<api_object, api_t>);
                        return this->method(name, arity,
                                            api_method{name, arity, [method](context &ctx, void *object, args input) {
                                                           return (static_cast<api_t *>(object)->*method)(ctx, input);
                                                       }});
                    }

                    template <class api_t>
                    binding &var(std::string_view name, value (api_t::*getter)(context &)) {
                        static_assert(std::is_base_of_v<api_object, api_t>);
                        return method(name, 0,
                                      api_method{name, 0,
                                                 [getter](context &ctx, void *object, args) {
                                                     return (static_cast<api_t *>(object)->*getter)(ctx);
                                                 },
                                                 true});
                    }

                    // Like event_poster::post, the event copy must own its data. Convert only on the UI thread.
                    template <class event_t, class encode_t>
                    binding &event(std::string_view name, core::event_target source, encode_t encode) {
                        return add_event(name, [source, encode = std::move(encode)](
                                                   context &ctx, core::event_poster poster,
                                                   std::shared_ptr<detail::event_link> link) {
                            link->_source =
                                source.on<event_t>([poster, target = link->_sink.target()](const event_t &e) {
                                    poster.post(target, e);
                                });
                            link->_receiver =
                                link->_sink.on<event_t>([&ctx, weak = std::weak_ptr(link), encode](const event_t &e) {
                                    auto live = weak.lock();
                                    if (!live || !live->_source || !live->_dispatch)
                                        return;
                                    auto payload = encode(ctx, e);
                                    if (live->_source && live->_dispatch) {
                                        // A handler may unregister this very event during the call.
                                        auto dispatch = ctx.dup(live->_dispatch->view());
                                        ctx.call(dispatch.view(), payload.view());
                                    }
                                });
                        });
                    }

                    template <class event_t>
                    binding &event(std::string_view name, core::event_target source) {
                        if constexpr (std::is_empty_v<event_t>)
                            return event<event_t>(name, source, [](context &ctx, const event_t &) {
                                return ctx.object();
                            });
                        else
                            return event<event_t>(name, source, [](context &ctx, const event_t &e) {
                                return to_js(ctx, e);
                            });
                    }

                    registration release();

                private:
                    friend class api_bridge;
                    using connector =
                        std::function<void(context &, core::event_poster, std::shared_ptr<detail::event_link>)>;
                    binding &add_event(std::string_view name, connector connect);
                    void validate(std::string_view name) const;

                    binding(api_bridge &owner, node &target, std::shared_ptr<state> state)
                        : _owner(&owner), _target(&target), _state(std::move(state)) {}

                    api_bridge *_owner{};
                    node *_target{};
                    std::shared_ptr<state> _state;
            };

            class registration final {
                public:
                    registration() = default;
                    registration(registration &&) noexcept = default;
                    registration &operator=(registration &&) noexcept = default;
                    registration(const registration &) = delete;
                    registration &operator=(const registration &) = delete;
                    ~registration();

                private:
                    friend class api_bridge;

                    explicit registration(std::shared_ptr<state> value) : _state(std::move(value)) {}

                    std::shared_ptr<state> _state;
            };

            explicit api_bridge(context &ctx);
            api_bridge(context &ctx, core::event_queue &events);
            ~api_bridge();
            api_bridge(const api_bridge &) = delete;
            api_bridge &operator=(const api_bridge &) = delete;

            binding bind(std::string_view object_name, api_object &object);
            binding bind(std::span<const std::string_view> object_path, api_object &object);
            void install();

        private:
            node &ensure_object(node &parent, std::string_view name);
            value build(node &entry);
            context &_ctx;
            bool _installed{};
            std::optional<core::event_poster> _poster;
            std::optional<value> _event_factory;
            std::shared_ptr<node> _root;
    };

}  // namespace elt::js
