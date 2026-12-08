#include <cstdlib>
#include <elt/core/uitree.hpp>
#include <elt/ui/ctrl/factory.hpp>
#include <elt/ui/ctrl_scene.hpp>
#include <elt/ui/layout/column.hpp>
#include <iostream>
#include <stdexcept>
#include <string_view>

using namespace elt::core;

#define CHECK(...)                                                                                                     \
    do {                                                                                                               \
        if (!(__VA_ARGS__)) {                                                                                          \
            std::cerr << "Failed at line " << __LINE__ << ": " #__VA_ARGS__ << '\n';                                   \
            std::exit(1);                                                                                              \
        }                                                                                                              \
    } while (false)

namespace {
    class parent_probe final : public ctrl {
        public:
            explicit parent_probe(bool accepts) : _accepts(accepts) {}

            bool accepts_children() const noexcept override {
                return _accepts;
            }

            elt::sz measure(ctrl_props, elt::ui::layout::constraints, elt::ui::layout::measure_ctx,
                            elt::ui::layout::children &) const override {
                return {};
            }

        private:
            bool _accepts;
    };

    void parent_capability() {
        uitree tree;
        bool rejected{};
        try {
            tree.create(node_kind::view, nullptr);
        } catch (const std::invalid_argument &) {
            rejected = true;
        }
        CHECK(rejected && tree.size() == 0 && tree.revision() == 0);

        // Deliberately disagree with the kind tags: only the actual ctrl decides.
        const auto parent = tree.create(node_kind::text, std::make_unique<parent_probe>(true));
        const auto leaf = tree.create(node_kind::view, std::make_unique<parent_probe>(false));
        CHECK(tree.insert(parent, leaf));
        CHECK(!tree.insert(leaf, parent));
        const auto child = tree.create(node_kind::text, std::make_unique<parent_probe>(false));
        CHECK(!tree.insert(leaf, child));
        CHECK(!tree.read(child)->_parent);
    }
}  // namespace

void uitree_operations() {
    parent_capability();
    uitree controls;
    CHECK(controls.revision() == 0);
    const auto root = controls.create(node_kind::view, elt::ui::make_ctrl(node_kind::view));
    const auto panel = controls.create(node_kind::view, elt::ui::make_ctrl(node_kind::view));
    const auto text = controls.create(node_kind::text, elt::ui::make_ctrl(node_kind::text));
    CHECK(controls.revision() == 3);
    CHECK(!controls.read(text)->_parent);
    CHECK(controls.insert(root, panel));
    CHECK(controls.insert(root, text, 0));
    CHECK(controls.read(root)->_children == std::vector{text, panel});
    auto rev = controls.revision();
    CHECK(controls.insert(root, text, 0));  // No-op move to the same slot.
    CHECK(controls.revision() == rev);
    CHECK(controls.insert(root, text));  // Move within the same parent.
    CHECK(controls.revision() == rev + 1);
    CHECK(controls.read(root)->_children == std::vector{panel, text});
    rev = controls.revision();
    CHECK(!controls.insert(panel, root));
    CHECK(!controls.insert(text, text));
    CHECK(!controls.insert(text, panel));  // Leaf cannot parent children.
    CHECK(!controls.insert(panel, text, 1));
    CHECK(controls.revision() == rev);
    CHECK(controls.read(root)->_children == std::vector{panel, text});
    CHECK(controls.insert(panel, text));  // Reparent without changing identity.
    CHECK(controls.revision() == rev + 1);
    CHECK(controls.read(root)->_children == std::vector{panel});
    CHECK(controls.read(text)->_parent == panel);
    rev = controls.revision();
    CHECK(controls.set_text(text, "hello"));
    CHECK(controls.revision() == rev + 1);
    CHECK(controls.set_text(text, "hello"));  // No-op text write.
    CHECK(controls.revision() == rev + 1);
    CHECK(controls.set_enabled(text, true));  // No-op enabled write.
    CHECK(controls.revision() == rev + 1);
    CHECK(controls.set_enabled(text, false));
    CHECK(controls.revision() == rev + 2);
    const auto col = controls.create(node_kind::column, elt::ui::make_ctrl(node_kind::column));
    auto *col_ctrl = dynamic_cast<elt::ui::column *>(controls.control(col));
    const auto col_weak = controls.weak_control(col);
    CHECK(col_ctrl != nullptr);
    rev = controls.revision();
    CHECK(col_ctrl->set_spacing(40, 8));
    CHECK(controls.revision() == rev + 1);
    CHECK(!col_ctrl->set_spacing(40, 8));  // No-op spacing write.
    CHECK(controls.revision() == rev + 1);
    const auto col_hold = col_weak.lock();
    CHECK(controls.remove(col));
    rev = controls.revision();
    CHECK(static_cast<elt::ui::column *>(col_hold.get())->set_spacing(10, 4));
    CHECK(controls.revision() == rev);  // Retired control must not touch the tree.
    CHECK(controls.remove(panel));
    CHECK(controls.revision() == rev + 1);
    CHECK(controls.read(root)->_children.empty());
    CHECK(!controls.read(panel) && !controls.read(text));
    CHECK(!controls.set_text(text, "stale") && !controls.insert(root, text) && !controls.remove(text));
    CHECK(controls.create(node_kind::text, elt::ui::make_ctrl(node_kind::text)) != text);
}

void counter() {
    uitree tree;
    const auto root = tree.create(node_kind::view, elt::ui::make_ctrl(node_kind::view));
    const auto text = tree.create(node_kind::text, elt::ui::make_ctrl(node_kind::text));
    const auto button = tree.create(node_kind::button, elt::ui::make_ctrl(node_kind::button));
    CHECK(tree.insert(root, text) && tree.insert(root, button));
    CHECK(tree.set_text(text, "0") && tree.set_text(button, "+1"));
    const auto before = tree.read(text);
    elt::ui::ctrl_scene scene(tree, root);
    auto token = tree.control(button)->on<event::ctrl::click>([&tree, text, count = 0](const auto &) mutable {
        CHECK(tree.set_text(text, std::to_string(++count)));
    });
    CHECK(scene.dispatch_click(button) && scene.dispatch_click(button));
    CHECK(tree.read(text)->_text == "2" && before->_text == "0");
    CHECK(tree.set_enabled(root, false));
    CHECK(!scene.dispatch_click(button));
    CHECK(tree.set_enabled(root, true));
    CHECK(scene.dispatch_click(button) && tree.read(text)->_text == "3");
    CHECK(tree.remove(root));
    CHECK(!tree.read(text) && !scene.dispatch_click(button) && !token);
}

void event_lifetime() {
    uitree tree, foreign;
    const auto root = tree.create(node_kind::view, elt::ui::make_ctrl(node_kind::view));
    const auto parent = tree.create(node_kind::view, elt::ui::make_ctrl(node_kind::view));
    const auto button = tree.create(node_kind::button, elt::ui::make_ctrl(node_kind::button));
    const auto sibling = tree.create(node_kind::button, elt::ui::make_ctrl(node_kind::button));
    foreign.create(node_kind::view, elt::ui::make_ctrl(node_kind::view));
    foreign.create(node_kind::view, elt::ui::make_ctrl(node_kind::view));
    foreign.create(node_kind::button, elt::ui::make_ctrl(node_kind::button));
    const auto weak = tree.weak_control(button);
    CHECK(!foreign.id_of(*weak.lock()));
    CHECK(tree.insert(root, parent) && tree.insert(parent, button) && tree.insert(root, sibling));
    elt::ui::ctrl_scene scene(tree, root);
    int count{};
    auto other = tree.control(sibling)->on<event::ctrl::click>([&](const auto &) {
        ++count;
    });
    auto first = tree.control(button)->on<event::ctrl::click>([&](const auto &) {
        CHECK(tree.remove(parent));
        const auto still_alive = weak.lock();
        CHECK(still_alive && !tree.id_of(*still_alive));
        CHECK(!scene.dispatch_click(button) && scene.dispatch_click(sibling));
    });
    auto second = tree.control(button)->on<event::ctrl::click>([](const auto &) {
        CHECK(false);
    });
    CHECK(scene.dispatch_click(button));
    CHECK(weak.expired() && count == 1 && !first && !second && other);
}

int main(int argc, char **argv) {
    if (argc != 2)
        return 2;
    const std::string_view test = argv[1];
    if (test == "uitree")
        uitree_operations();
    else if (test == "counter")
        counter();
    else if (test == "events")
        event_lifetime();
    else
        return 2;
}
