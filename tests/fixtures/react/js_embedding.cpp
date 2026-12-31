#include <algorithm>
#include <chrono>
#include <elt/gfx/display_list.hpp>
#include <elt/runtime/react_host.hpp>
#include <elt/runtime/react_view.hpp>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <type_traits>

#include "js/api_bridge.hpp"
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

    struct sample_api final : js::api_object {
            int _base{};

            js::value get(js::context &ctx, js::args input) {
                static_cast<void>(input);
                return ctx.integer(_base + 7);
            }

            js::value label(js::context &ctx) {
                return ctx.string("sample");
            }
    };

    void verify_api_bridge_lifetime() {
        js::runtime rt;
        js::context ctx(rt);
        js::api_bridge bridge(ctx);
        js::api_bridge::registration api_registration;
        sample_api api;
        api._base = 35;
        auto app_binding = bridge.bind("app", api);
        app_binding.method("getValue", &sample_api::get).var("label", &sample_api::label);
        api_registration = app_binding.release();
        sample_api token_api;
        token_api._base = 35;
        auto os_binding = bridge.bind("os", token_api);
        os_binding.method("getValue", &sample_api::get);
        auto token_registration = os_binding.release();
        bridge.install();
        ctx.evaluate(
            "if (os.getValue() !== 42 || app.label !== 'sample') throw Error('registered API result mismatch'); "
            "globalThis.savedApiMethod = app.getValue; globalThis.savedTokenMethod = os.getValue;");
        token_registration = {};
        api_registration = {};
        bool unavailable = false;
        bool token_unavailable = false;
        try {
            ctx.evaluate("savedApiMethod();");
        } catch (const std::runtime_error &error) {
            unavailable = std::string_view(error.what()).find("api_unavailable") != std::string_view::npos;
        }
        try {
            ctx.evaluate("savedTokenMethod();");
        } catch (const std::runtime_error &error) {
            token_unavailable = std::string_view(error.what()).find("api_unavailable") != std::string_view::npos;
        }
        require(unavailable && token_unavailable, "expired API object or registration did not fail safely");
    }

    struct file_opened {
            std::string _path;
    };

    js::value to_js(js::context &ctx, const file_opened &event) {
        auto payload = ctx.object();
        ctx.set(payload.view(), "path", ctx.string(event._path));
        return payload;
    }

    struct event_api final : js::api_object {
            core::event_scope _events;

            js::value close(js::context &ctx, js::args) {
                _events.close();
                return ctx.undefined();
            }

            js::value open(js::context &ctx, js::args input) {
                return ctx.integer(static_cast<int>(_events.emit(file_opened{ctx.to_string(input[0])})));
            }
    };

    void verify_bridge_events() {
        js::runtime rt;
        js::context ctx(rt);
        core::event_queue queue;
        event_api api;
        js::api_bridge bridge(ctx, queue);
        auto token = bridge.bind("app", api)
                         .method("open", &event_api::open, 1)
                         .event<file_opened>("fileOpened", api._events.target())
                         .release();
        bridge.install();
        ctx.evaluate(R"(
            const seen = []
            const channel = app.fileOpened
            const first = channel.subscribe(({path}) => {
                seen.push(path)
                if (path === 'first') {
                    second.unsubscribe()
                    second.unsubscribe()
                    channel.subscribe(e => seen.push('late:' + e.path))
                    app.open('next')
                }
            })
            const second = channel.subscribe(() => { throw Error('cancelled listener ran') })
            if (app.open('first') !== 1 || seen.length) throw Error('native listener count or reentry')
        )");
        rt.collect();
        require(queue.dispatch_one() && queue.pending() == 1, "nested event was not deferred");
        ctx.evaluate("if (seen.join() !== 'first') throw Error('listener snapshot changed')");
        require(queue.dispatch_one(), "missing nested event");
        ctx.evaluate(R"(
            if (seen.join() !== 'first,next,late:next') throw Error('unexpected event delivery')
            first.unsubscribe()
        )");
        require(api._events.emit(file_opened{"third"}) == 1 && queue.dispatch_one(), "native emission failed");
        ctx.evaluate("if (seen.join() !== 'first,next,late:next,late:third') throw Error('unsubscribe failed')");
        api._events.emit(file_opened{"stale"});
        token = {};
        require(api._events.emit(file_opened{"ignored"}) == 0 && queue.dispatch_one(), "registration leaked");
        ctx.evaluate(R"(
            if (seen.length !== 4) throw Error('revoked event delivered')
            try { channel.subscribe(() => {}); throw Error('stale channel accepted') }
            catch (e) { if (!String(e).includes('api_unavailable')) throw e }
        )");
    }

    void verify_event_teardown() {
        for (int drop = 0; drop < 3; ++drop) {
            js::runtime rt;
            js::context ctx(rt);
            core::event_queue queue;
            core::event_scope source;
            auto api = std::make_unique<sample_api>();
            auto bridge = std::make_unique<js::api_bridge>(ctx, queue);
            auto token = bridge->bind("app", *api)
                             .event<int>("changed", source.target(),
                                         [](js::context &ctx, int n) {
                                             return ctx.integer(n);
                                         })
                             .release();
            bridge->install();
            ctx.evaluate("let last = 0; app.changed.subscribe(n => last = n)");
            require(source.emit(1) == 1 && queue.dispatch_one(), "missing event");
            source.emit(2);
            if (drop == 0)
                api.reset();
            else if (drop == 1)
                bridge.reset();
            else
                source.close();
            require(source.emit(3) == 0 && queue.dispatch_one(), "event source still connected");
            ctx.evaluate("if (last !== 1) throw Error('stale delivery')");
        }
    }

    void verify_event_close_during_dispatch() {
        js::runtime rt;
        js::context ctx(rt);
        core::event_queue queue;
        event_api api;
        js::api_bridge bridge(ctx, queue);

        struct ready {};

        auto app = bridge.bind("app", api);
        app.method("close", &event_api::close).event<ready>("ready", api._events.target());
        bool duplicate = false;
        try {
            app.method("ready", &event_api::open);
        } catch (const std::invalid_argument &) {
            duplicate = true;
        }
        require(duplicate, "method shadowed event");
        bridge.install();
        ctx.evaluate(R"(
            app.ready.subscribe(app.close)
            app.ready.subscribe(() => { throw Error('closed event still dispatching') })
        )");
        require(api._events.emit(ready{}) == 1 && queue.dispatch_one() && api._events.target().expired(),
                "closing the source from JS did not stop dispatch");
    }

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

    void verify_instance_messages() {
        runtime::react_host target, tool;
        target.evaluate("if (typeof __eltMessages !== 'undefined') throw Error('unexpected native messaging');");
        std::string observed;
        tool.on_message([&](std::string_view msg) {
            observed = msg;
        });
        tool.evaluate("__eltMessages.listen(x => { __eltMessages.post(x); return x !== 'ignored'; });");
        const std::string payload = "quote '\"; not JS";
        require(tool.send_message(payload) && observed == payload, "message should round-trip as data");
        require(!target.send_message("sample"), "untrusted host should not route native tool messages");
        require(!tool.send_message("ignored"), "honor unhandled messages");
        tool.on_message({});
        require(!tool.send_message("sample"), "revoked message channel must stop dispatching");
    }

    void verify_ui_scale() {
        runtime::react_host host;
        host.evaluate("elt.window.setUiScale(1.25)");
        require(host.window_ui_scale() == 1.25f, "initial UI scale was not retained before window creation");
        host.evaluate("elt.window.setUiScale(99)");
        require(host.window_ui_scale() == 3.0f, "UI scale upper bound was not enforced");

        static_cast<void>(host.take_window_decor());
        float observed = 0.0f;
        host.on_ui_scale([&](float scale) {
            observed = scale;
        });
        host.evaluate("elt.window.setUiScale(0.75)");
        require(host.window_ui_scale() == 0.75f && observed == 0.75f,
                "runtime UI scale update was not delivered to the window");
    }

    void verify_embedded_sources() {
        runtime::react_host preview;
        preview.enable_inspection();
        preview.evaluate(R"(
            const i=__elateInspector;
            for(const path of ['/etc/passwd','../private','a/../../escape','a//x','a/.hidden/x','node_modules/pkg/a.jsx',
                               'file:///keys','C:\\private','https://host/secret'])
                if(i.source(path,'no') !== 0) throw Error('invalid display path accepted');
            const f=i.source('view/a.jsx','first\n  <button />\r\nlast');
            if(!f || i.source('view/a.jsx','first\n  <button />\r\nlast') !== f ||
               i.source('view/a.jsx','replaced') !== 0 || i.source('huge.jsx','z'.repeat(256*1024+1)) !== 0)
                throw Error('source must be immutable and bounded');
            i.begin();
            i.row(1,0,'old-bundle',undefined,{}); // Old bundles have no fabricated source.
            i.row(2,0,'invalid-file',undefined,{},f+1,2,3);
            i.row(3,0,'invalid-line',undefined,{},f,7,3);
            i.row(4,0,'valid',undefined,{},f,2,3);
            i.end();
        )");
        const auto nodes = preview.inspection_tree();
        require(nodes.size() == 4 && !nodes[0]._source && !nodes[1]._source && !nodes[2]._source && nodes[3]._source,
                "source validation failed or legacy node gained invented source");
        const auto *doc = preview.inspection_source(nodes[3]._source->_file);
        require(doc && doc->line(2) == "  <button />" && !preview.inspection_source(0),
                "embedded source reader lost the original line");
        runtime::react_host other;
        other.enable_inspection();
        require(!other.inspection_source(nodes[3]._source->_file), "source leaked across preview runtimes");
    }

    void verify_platform_primitives() {
        using namespace std::chrono;
        runtime::react_host host;
        const auto now = duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
        host.evaluate("if (Math.abs(Date.now() - " + std::to_string(now) +
                      ") > 120000) throw Error('JS wall clock is not Unix milliseconds');");
        // The Viewer bootstraps its global script once and uses the closures on later draws.
        host.evaluate(R"(
            let frame = 0;
            const step = 2;
            function makeNext() { return () => frame += step; }
            globalThis.nextFrame = makeNext();
        )");
        host.evaluate(R"(
            if (nextFrame() !== 2 || nextFrame() !== 4 || frame !== 4)
                throw Error('global closure did not preserve its kind or capture');
        )");
        host.evaluate(R"(
            const n = (1n<<104n)+17n;
            const q = 209097006223213097154095374082n;
            if (n/97n !== q || n%97n !== 79n) throw Error('BigInt limb arithmetic');
            const re = /^(?:(\w+):(\d+))$/;
            if (re.exec('clock:42')?.[2] !== '42') throw Error('RegExp bytecode');
            const r = Math.random();
            if (!(r >= 0 && r < 1)) throw Error('invalid initial random state');
            if (Infinity !== Number.POSITIVE_INFINITY || -Infinity !== Number.NEGATIVE_INFINITY ||
                Number(' +Infinity ') !== Infinity || Number(' -Infinity ') !== -Infinity ||
                parseFloat('+Infinity suffix') !== Infinity || parseFloat('-Infinity suffix') !== -Infinity ||
                Math.min() !== Infinity || Math.max() !== -Infinity)
                throw Error('incorrect signed infinity');

            // Exercise conversions between borrowed and owned JS values across VM/host paths.
            class Branded {
                #value = 19;
                get value() { return this.#value; }
                static has(obj) { return #value in obj; }
            }
            const obj = new Branded();
            const weak = new WeakRef(obj);
            const map = new Map([[-0, obj]]);
            let visit;
            map.forEach((val, k, self) => { if (Object.is(k, 0) && self === map) visit = val; });
            if (!Branded.has(obj) || Branded.has({}) || obj.value !== 19 ||
                weak.deref() !== obj || map.get(0) !== obj || visit !== obj)
                throw Error('incorrect borrowed value, private brand, or map key');
            const items = Uint8Array.from([3, 1, 2], (n, i) => n + i);
            items.sort((a, b) => a - b);
            if (items.join(',') !== '2,3,4') throw Error('typed array callback or sort');
        )");
    }

    struct cross_context_probe {
            js::context &_second;

            js::value dispatch(js::args, int) {
                _second.evaluate("throw new TypeError('second context boom');");
                return _second.undefined();
            }
    };

    void verify_multi_context_isolation() {
        js::runtime rt;
        js::context first(rt);
        js::context second(rt);
        cross_context_probe bridge{second};
        first.bind<&cross_context_probe::dispatch>(bridge);
        auto global = first.global();
        first.define(global.view(), "callSecond", 0, 0);

        bool caught_second = false;
        try {
            first.evaluate("callSecond();");
        } catch (const std::runtime_error &e) {
            caught_second = std::string_view(e.what()).find("second context boom") != std::string_view::npos;
        }
        require(caught_second, "exception from a second context in the same runtime lost its diagnostic or leaked");

        // Both contexts in the shared runtime must remain usable with no lingering pending exception.
        first.evaluate("globalThis.okFirst = 1;");
        second.evaluate("globalThis.okSecond = 2;");
    }

    void verify_reentrant_native_callbacks() {
        js::runtime rt;
        js::context ctx(rt);
        auto global = ctx.global();
        const std::string expected_fn(128, 'f');
        const std::string expected_getter(128, 'g');

        ctx.define(global.view(), "reenterFn", 0, [&ctx, &global, captured = expected_fn](js::args) {
            for (int i = 0; i < 64; ++i) {
                const auto fn_name = "dynFn" + std::to_string(i);
                const auto getter_name = "dynGetter" + std::to_string(i);
                ctx.define(global.view(), fn_name.c_str(), 0, [&ctx, i](js::args) {
                    return ctx.integer(i);
                });
                ctx.define_getter(global.view(), getter_name.c_str(), [&ctx, i](js::args) {
                    return ctx.integer(i + 100);
                });
            }
            return ctx.string(captured);
        });

        ctx.define_getter(global.view(), "reenterGetter", [&ctx, &global, captured = expected_getter](js::args) {
            for (int i = 64; i < 128; ++i) {
                const auto fn_name = "dynFn" + std::to_string(i);
                const auto getter_name = "dynGetter" + std::to_string(i);
                ctx.define(global.view(), fn_name.c_str(), 0, [&ctx, i](js::args) {
                    return ctx.integer(i);
                });
                ctx.define_getter(global.view(), getter_name.c_str(), [&ctx, i](js::args) {
                    return ctx.integer(i + 100);
                });
            }
            return ctx.string(captured);
        });

        const auto fn_val = ctx.evaluate_value("reenterFn()");
        const auto getter_val = ctx.evaluate_value("reenterGetter");
        const auto fn_result = ctx.to_string(fn_val.view());
        const auto getter_result = ctx.to_string(getter_val.view());
        require(fn_result == expected_fn && getter_result == expected_getter,
                "re-entrant native callback or getter corrupted captured state");
        ctx.evaluate(R"(
            if (dynFn0() !== 0 || dynFn63() !== 63 || dynFn127() !== 127)
                throw Error('re-entrantly defined native function mismatch');
            if (dynGetter0 !== 100 || dynGetter63 !== 163 || dynGetter127 !== 227)
                throw Error('re-entrantly defined native getter mismatch');
        )");
    }

    void verify_module_loader_lifetime() {
        {
            js::runtime rt;
            js::context survivor(rt);
            {
                js::context loader_ctx(rt);
                loader_ctx.evaluate_modules({
                    "entry.js",
                    {
                        {"dep.js", "export const value = 41;"},
                        {"entry.js", "import { value } from 'dep.js'; globalThis.loaded = value + 1;"},
                    },
                });
                const auto loaded = loader_ctx.evaluate_value("globalThis.loaded");
                require(loader_ctx.to_int32(loaded.view()) == 42, "initial module graph did not evaluate");
            }
            // loader_ctx is destroyed; triggering module resolution on survivor must not dereference a dangling loader.
            survivor.evaluate(
                "globalThis.importErr = ''; import('dep.js').catch(e => { globalThis.importErr = String(e); });");
            while (rt.has_jobs())
                rt.run_job();
            const auto import_err = survivor.evaluate_value("globalThis.importErr");
            require(!survivor.to_string(import_err.view()).empty(),
                    "dynamic import after loader context destruction did not reject cleanly");

            // Survivor must still be able to evaluate its own module graph.
            survivor.evaluate_modules({
                "main.js",
                {
                    {"helper.js", "export const n = 7;"},
                    {"main.js", "import { n } from 'helper.js'; globalThis.survivorLoaded = n * 6;"},
                },
            });
            const auto survivor_loaded = survivor.evaluate_value("globalThis.survivorLoaded");
            require(survivor.to_int32(survivor_loaded.view()) == 42,
                    "survivor context failed to load its own module graph");
        }

        // Verify loader is also cleared when module_entry throws.
        {
            js::runtime rt;
            js::context survivor(rt);
            {
                js::context failing(rt);
                bool failed = false;
                try {
                    failing.evaluate_modules({
                        "entry.js",
                        {
                            {"entry.js", "import { x } from 'missing.js'; globalThis.v = x;"},
                        },
                    });
                } catch (const std::runtime_error &) {
                    failed = true;
                }
                require(failed, "missing module import did not throw");
            }
            survivor.evaluate(
                "globalThis.importErr = ''; import('entry.js').catch(e => { globalThis.importErr = String(e); });");
            while (rt.has_jobs())
                rt.run_job();
            const auto import_err = survivor.evaluate_value("globalThis.importErr");
            require(!survivor.to_string(import_err.view()).empty(),
                    "dynamic import after failed module context destruction did not reject cleanly");
        }

        // Verify destroying a sibling context during active module evaluation does not clear the active loader.
        {
            js::runtime rt;
            auto sibling = std::make_unique<js::context>(rt);
            js::context active(rt);
            auto global = active.global();
            active.define(global.view(), "dropSibling", 0, [&active, &sibling](js::args) {
                sibling.reset();
                return active.undefined();
            });
            active.evaluate_modules({
                "entry.js",
                {
                    {"dep.js", "dropSibling(); export const ok = 99;"},
                    {"entry.js", "import { ok } from 'dep.js'; globalThis.afterDrop = ok;"},
                },
            });
            const auto after_drop = active.evaluate_value("globalThis.afterDrop");
            require(!sibling && active.to_int32(after_drop.view()) == 99,
                    "destroying a sibling context disrupted active module evaluation");
        }
    }

    void verify_compile_only_checks() {
        js::runtime rt;
        js::context survivor(rt);

        {
            js::context validator(rt);
            const build::mod_graph valid_graph{
                "entry.js",
                {
                    {"dep.js", "globalThis.depRan = true; export const answer = 42;"},
                    {"entry.js",
                     "import { answer } from 'dep.js'; globalThis.entryRan = true; throw new Error(String(answer));"},
                },
            };
            validator.check_modules(valid_graph);
            validator.check_script("globalThis.scriptRan = true; throw new Error('must not run');");

            const auto side_effects =
                validator.evaluate_value("Boolean(globalThis.depRan || globalThis.entryRan || globalThis.scriptRan)");
            require(!validator.to_bool(side_effects.view()), "compile-only check executed user code");

            bool syntax_script_failed = false;
            try {
                validator.check_script("const x = 1; const x = 2;");
            } catch (const std::runtime_error &e) {
                syntax_script_failed = std::string_view(e.what()).find("SyntaxError") != std::string_view::npos;
            }
            require(syntax_script_failed, "check_script did not report SyntaxError");

            bool syntax_module_failed = false;
            try {
                const build::mod_graph bad_syntax{"entry.js", {{"entry.js", "const y = 1; const y = 2;"}}};
                validator.check_modules(bad_syntax);
            } catch (const std::runtime_error &e) {
                syntax_module_failed = std::string_view(e.what()).find("SyntaxError") != std::string_view::npos;
            }
            require(syntax_module_failed, "check_modules did not report SyntaxError");

            bool duplicate_failed = false;
            try {
                const build::mod_graph duplicate{
                    "entry.js",
                    {
                        {"entry.js", "export const a = 1;"},
                        {"entry.js", "export const b = 2;"},
                    },
                };
                validator.check_modules(duplicate);
            } catch (const std::invalid_argument &e) {
                duplicate_failed = std::string_view(e.what()) == "Duplicate Elate module";
            }
            require(duplicate_failed, "check_modules did not reject duplicate module ID");

            bool missing_entry_failed = false;
            try {
                const build::mod_graph missing_entry{"missing.js", {{"entry.js", "export const a = 1;"}}};
                validator.check_modules(missing_entry);
            } catch (const std::invalid_argument &e) {
                missing_entry_failed = std::string_view(e.what()) == "Missing Elate entry module";
            }
            require(missing_entry_failed, "check_modules did not reject missing entry module");

            bool missing_dep_failed = false;
            try {
                const build::mod_graph missing_dep{"entry.js", {{"entry.js", "import { x } from 'absent.js';"}}};
                validator.check_modules(missing_dep);
            } catch (const std::runtime_error &e) {
                missing_dep_failed = std::string_view(e.what()).find("Module is not in this Elate module graph") !=
                                     std::string_view::npos;
            }
            require(missing_dep_failed, "check_modules did not reject missing imported module");
        }

        // Verify no dangling module loader remains after check_modules contexts are destroyed.
        survivor.evaluate(
            "globalThis.importErr = ''; import('dep.js').catch(e => { globalThis.importErr = String(e); });");
        while (rt.has_jobs())
            rt.run_job();
        const auto import_err = survivor.evaluate_value("globalThis.importErr");
        require(!survivor.to_string(import_err.view()).empty(),
                "dynamic import after check_modules context destruction did not reject cleanly");
    }

    void verify_define_getter_error_cleanup() {
        js::runtime rt;
        js::context first(rt);
        js::context second(rt);
        auto foreign_same_rt = second.object();
        bool rejected_same_rt = false;
        try {
            first.define_getter(foreign_same_rt.view(), "leakedSameRt", [&first](js::args) {
                return first.integer(1);
            });
        } catch (const std::invalid_argument &) {
            rejected_same_rt = true;
        }
        require(rejected_same_rt, "define_getter accepted an object from a sibling context");

        {
            js::runtime other_rt;
            js::context other(other_rt);
            auto foreign_other_rt = other.object();
            bool rejected_other_rt = false;
            try {
                first.define_getter(foreign_other_rt.view(), "leakedOtherRt", [&first](js::args) {
                    return first.integer(2);
                });
            } catch (const std::invalid_argument &) {
                rejected_other_rt = true;
            }
            require(rejected_other_rt, "define_getter accepted an object from another runtime");
        }

        auto non_object = first.null();
        bool rejected_non_object = false;
        try {
            first.define_getter(non_object.view(), "blockedGetter", [&first](js::args) {
                return first.integer(3);
            });
        } catch (const std::runtime_error &) {
            rejected_non_object = true;
        }
        require(rejected_non_object, "define_getter unexpectedly succeeded on a non-object");

        auto global = first.global();
        first.define_getter(global.view(), "validGetter", [&first](js::args) {
            return first.integer(77);
        });
        const auto valid_getter = first.evaluate_value("validGetter");
        require(first.to_int32(valid_getter.view()) == 77,
                "context was left unusable after failed define_getter calls");
    }

    void verify_embedded_view() {
        runtime::react_view view;
        require(!view.ready() && view.frame().empty() && !view.next_task_delay(), "new view is not empty");
        const auto make_host = [] {
            auto host = std::make_unique<runtime::react_host>();
            host->evaluate(R"(
                if (globalThis.__eltMessages) throw Error('unexpected panel channel');
                const h = globalThis.__elateReactHost;
                const button = h.create('button');
                h.move(h.root, button);
                h.text(button, 'before');
                h.onClick(button, () => h.text(button, 'after'));
            )");
            return host;
        };
        view.mount(make_host());
        const auto text = [&] {
            const auto &tree = view.host()->uitree();
            return tree.inspect(tree.inspect(view.host()->root())->_children.at(0))->_text;
        };
        require(view.layout({180, 90}, 1) && !view.layout({180, 90}, 1), "view layout cache missed");
        require(view.layout({180, 90}, 1.5f) && view.layout({200, 90}, 1.5f), "view metrics not invalidated");
        gfx::display_list commands;
        view.paint(commands, {50, 30});
        view.paint(commands, {-10, 5});
        require(!view.layout({200, 90}, 1.5f), "moving view triggered layout");
        auto bad = make_host();
        bad->evaluate("h.beginCommit()");
        bool rejected = false;
        try {
            view.mount(std::move(bad));
        } catch (const std::invalid_argument &) {
            rejected = true;
        }
        require(rejected && view.ready() && !view.frame().empty(), "bad candidate replaced live view");
        const auto bounds = view.frame().back()._bounds;
        const pt center{bounds._left + bounds.width() / 2, bounds._top + bounds.height() / 2};
        view.pointer(ui::ptr_phase::down, center);
        view.pointer(ui::ptr_phase::cancel);
        view.pointer(ui::ptr_phase::up, center);
        require(text() == "before", "cancelled view click dispatched");
        view.pointer(ui::ptr_phase::down, center);
        view.pointer(ui::ptr_phase::up, center);
        require(text() == "after", "embedded input did not reach JS");
        // evaluate() and host.click() drain immediately. Dispatch a native intent to leave a pending JS job.
        view.host()->evaluate("h.onClick(button, () => Promise.resolve().then(() => h.text(button, 'task')))");
        view.host()->input().dispatch_click(view.frame().back()._id);
        require(view.next_task_delay() && view.drain_ready_tasks() && text() == "task", "view task not delivered");
        view.mount(make_host());
        require(view.frame().empty() && view.layout({200, 90}, 1.5f) && text() == "before", "stale mounted scene");
        view.clear();
        require(!view.ready() && view.frame().empty() && !view.pointer(ui::ptr_phase::down, center),
                "unmounted view accepted input");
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

    void verify_reentrant_window_set_props() {
        runtime::react_host host;
        host.evaluate(R"(
            const bridge = globalThis.__elateReactHost;
            const target = bridge.create('window');
            bridge.move(bridge.root, target);

            // Re-entrant getter and toString() forcing _window_records reallocation.
            const props = {};
            Object.defineProperty(props, 'windowTitle', {
                enumerable: true,
                get() {
                    for (let i = 0; i < 64; ++i)
                        bridge.create('window');
                    return 'Reallocated Title';
                }
            });
            Object.defineProperty(props, 'windowMode', {
                enumerable: true,
                get() {
                    return {
                        toString() {
                            for (let i = 0; i < 64; ++i)
                                bridge.create('window');
                            return 'owned';
                        }
                    };
                }
            });
            bridge.setProps(target, props);

            // Re-entrant windowTitle getter that removes the target window mid-setProps.
            const doomedTitle = bridge.create('window');
            bridge.move(bridge.root, doomedTitle);
            let removedTitleError = false;
            try {
                const bag = {};
                Object.defineProperty(bag, 'windowTitle', {
                    enumerable: true,
                    get() {
                        bridge.remove(bridge.root, doomedTitle);
                        return 'Removed Title';
                    }
                });
                bridge.setProps(doomedTitle, bag);
            } catch (e) {
                removedTitleError = String(e).includes('stale or foreign Elate control');
            }
            if (!removedTitleError)
                throw Error('setProps did not reject window removed during windowTitle getter');

            // Re-entrant windowMode getter that removes the target window mid-setProps.
            const doomedMode = bridge.create('window');
            bridge.move(bridge.root, doomedMode);
            let removedModeError = false;
            try {
                const bag = {};
                Object.defineProperty(bag, 'windowMode', {
                    enumerable: true,
                    get() {
                        bridge.remove(bridge.root, doomedMode);
                        return 'owned';
                    }
                });
                bridge.setProps(doomedMode, bag);
            } catch (e) {
                removedModeError = String(e).includes('stale or foreign Elate control');
            }
            if (!removedModeError)
                throw Error('setProps did not reject window removed during windowMode getter');

            // Invalid windowMode still throws the validation error.
            let invalidModeError = false;
            try {
                bridge.setProps(target, {windowMode: 'floating'});
            } catch (e) {
                invalidModeError = String(e).includes('invalid nested Window mode');
            }
            if (!invalidModeError)
                throw Error('setProps did not reject invalid windowMode');
        )");
        const auto target_id = host.uitree().inspect(host.root())->_children.at(0);
        const auto records = host.window_records();
        const auto it = std::find_if(records.begin(), records.end(), [target_id](const auto &record) {
            return record._node == target_id;
        });
        require(it != records.end() && it->_title == "Reallocated Title" && it->_mode == "owned",
                "re-entrant windowTitle/windowMode setProps lost updates after reallocation");
    }
}  // namespace

int elt::test::run_js_embedding() {
    try {
        verify_failed_candidate();
        verify_api_bridge_lifetime();
        verify_bridge_events();
        verify_event_teardown();
        verify_event_close_during_dispatch();
        verify_multi_context_isolation();
        verify_reentrant_native_callbacks();
        verify_module_loader_lifetime();
        verify_compile_only_checks();
        verify_define_getter_error_cleanup();
        verify_embedded_view();
        verify_old_host();
        verify_reentrant_window_set_props();
        verify_platform_primitives();
        verify_instance_messages();
        verify_ui_scale();
        verify_embedded_sources();
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
