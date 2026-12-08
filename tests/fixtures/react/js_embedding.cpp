#include <elt/runtime/react_host.hpp>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <type_traits>

#include "js/engine.hpp"
#include "suite.hpp"

namespace {
    using namespace elt;
    static_assert(!std::is_copy_constructible_v<js::value> && !std::is_copy_assignable_v<js::value>);
    static_assert(std::is_nothrow_move_constructible_v<js::value> && std::is_nothrow_move_assignable_v<js::value>);

    void require(bool ok, const char *message) {
        if (!ok)
            throw std::runtime_error(message);
    }

    struct payload {
            int &_finalized;

            static void finalize(std::unique_ptr<payload> item) noexcept {
                ++item->_finalized;
            }
    };

    struct probe {
            js::context &_ctx;
            const js::native_class<payload> &_class;
            int &_finalized;
            int &_called;

            js::value dispatch(js::args args, int op) {
                if (op == 0)
                    return _class.make(_ctx, std::make_unique<payload>(payload{_finalized}));
                if (op == 1)
                    return _ctx.number(_ctx.to_double(args[0]));
                ++_called;
                return _ctx.undefined();
            }
    };

    void verify_failed_candidate() {
        int finalized = 0, called = 0;
        {
            js::runtime rt;
            js::context ctx(rt);
            js::native_class<payload> type(rt, "EmbeddingTest");
            probe callbacks{ctx, type, finalized, called};
            ctx.bind<&probe::dispatch>(callbacks);
            auto global = ctx.global();
            ctx.define(global.view(), "makeProbe", 0, 0);
            ctx.define(global.view(), "convert", 1, 1);
            ctx.define(global.view(), "recordCall", 0, 2);
            ctx.evaluate(R"(
                const marker = new RangeError('original');
                try {
                    convert({ valueOf() { throw marker; } });
                    throw Error('conversion unexpectedly succeeded');
                } catch (error) {
                    if (error !== marker) throw Error('bridge replaced JS exception');
                }
                if (convert(42) !== 42) throw Error('context was left exceptional');
                globalThis.frozen = Object.freeze({});
            )");

            const auto props = ctx.own_properties(global.view());
            bool consumed_on_error = false;
            for (std::size_t i = 0; i < props.size(); ++i) {
                if (props.name(i) != "frozen")
                    continue;
                const auto frozen = props.get(global.view(), i);
                auto first = type.make(ctx, std::make_unique<payload>(payload{finalized}));
                auto second = std::move(first);
                auto target = ctx.undefined();
                target = std::move(second);
                try {
                    ctx.set(frozen.view(), "blocked", std::move(target));
                } catch (const std::runtime_error &) {
                    consumed_on_error = true;
                }
            }
            require(consumed_on_error && finalized == 1, "failed property set did not free moved value exactly once");

            {
                js::runtime other_rt;
                js::context other(other_rt);
                auto foreign = other.object();
                bool denied = false;
                try {
                    ctx.set(global.view(), "foreign", std::move(foreign));
                } catch (const std::invalid_argument &) {
                    denied = true;
                }
                require(denied, "cross-runtime value accepted");
            }

            bool threw = false;
            try {
                ctx.evaluate(R"(
                    (() => {
                        const handle = makeProbe();
                        Promise.resolve().then(() => recordCall(handle));
                    })();
                    throw Error('candidate rejected');
                )");
            } catch (const std::runtime_error &e) {
                threw = std::string_view(e.what()).find("candidate rejected") != std::string_view::npos;
            }
            require(threw && rt.has_jobs() && called == 0 && finalized == 1,
                    "failed candidate ran jobs or released a captured handle early");
        }
        require(finalized == 2 && called == 0, "teardown ran a job or failed to finalize the wrapper exactly once");
    }

    void verify_old_host() {
        runtime::react_host live;
        live.evaluate(R"(
            const bridge = globalThis.__elateReactHost;
            const button = bridge.create('button');
            bridge.move(bridge.root, button);
            bridge.text(button, 'before');
            bridge.onClick(button, () => bridge.text(button, 'after'));
        )");
        int called = 0;
        {
            runtime::react_host candidate;
            candidate.take_window_decor();
            candidate.on_window_title([&](std::string_view) {
                ++called;
            });
            bool threw = false;
            try {
                candidate.evaluate(R"(
                    (() => {
                        const bridge = globalThis.__elateReactHost;
                        const button = bridge.create('button');
                        const update = () => {
                            bridge.text(button, 'must not execute');
                            elt.window.configure('Unexpected task', 'custom');
                        };
                        Promise.resolve().then(update);
                        setTimeout(update, 0);
                    })();
                    throw Error('bad replacement');
                )");
            } catch (const std::runtime_error &e) {
                threw = std::string_view(e.what()).find("bad replacement") != std::string_view::npos;
            }
            require(threw && called == 0 && candidate.next_task_delay().has_value(),
                    "replacement evaluated pending work after a synchronous failure");
        }
        require(called == 0, "failed host executed callbacks while shutting down");
        const auto id = live.uitree().inspect(live.root())->_children.at(0);
        require(live.click(id) && live.uitree().inspect(id)->_text == "after",
                "old host stopped responding after failure");
    }
}  // namespace

int elt::test::run_js_embedding() {
    try {
        verify_failed_candidate();
        verify_old_host();
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
