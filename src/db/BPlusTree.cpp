#include "db/BPlusTree.h"

#include <algorithm>
#include <iterator>
#include <stdexcept>
#include <utility>

namespace db {

namespace {

bool lessThan(const Value& a, const Value& b) {
    return a < b;
}

bool equalKeys(const Value& a, const Value& b) {
    return !lessThan(a, b) && !lessThan(b, a);
}

} // namespace

BPlusTree::BPlusTree(std::size_t maxKeys)
    : root_(std::make_unique<Node>(true)),
      maxKeys_(maxKeys) {

    if (maxKeys_ < 3) {
        throw std::invalid_argument(
            "B+ tree requires at least three "
            "keys per node."
        );
    }
}

bool BPlusTree::empty() const noexcept {
    return uniqueKeys_ == 0;
}

std::size_t BPlusTree::uniqueKeyCount() const noexcept {
    return uniqueKeys_;
}

std::size_t BPlusTree::height() const noexcept {
    std::size_t levels = 0;
    const Node* node = root_.get();

    while (node != nullptr) {
        ++levels;

        if (node->leaf) {
            break;
        }

        node = node->children.front().get();
    }

    return levels;
}

const Value& BPlusTree::smallestKey(
    const Node& node
) {
    const Node* current = &node;

    while (!current->leaf) {
        current = current->children.front().get();
    }

    return current->keys.front();
}

void BPlusTree::rebuildSeparators(Node& node) {
    if (node.leaf) {
        return;
    }

    node.keys.clear();

    for (std::size_t i = 1;
         i < node.children.size();
         ++i) {

        node.keys.push_back(
            smallestKey(*node.children[i])
        );
    }
}

std::optional<BPlusTree::Split>
BPlusTree::insertRecursive(
    Node& node,
    const Value& key,
    std::size_t rowIndex
) {
    if (node.leaf) {
        auto position = std::lower_bound(
            node.keys.begin(),
            node.keys.end(),
            key,
            lessThan
        );

        const std::size_t index =
            static_cast<std::size_t>(
                position - node.keys.begin()
            );

        // Duplicate keys reference multiple rows.
        if (position != node.keys.end() &&
            equalKeys(*position, key)) {

            node.rowIndices[index].push_back(rowIndex);
            return std::nullopt;
        }

        node.keys.insert(position, key);

        node.rowIndices.insert(
            node.rowIndices.begin() +
                static_cast<std::ptrdiff_t>(index),
            std::vector<std::size_t>{rowIndex}
        );

        ++uniqueKeys_;

        if (node.keys.size() <= maxKeys_) {
            return std::nullopt;
        }

        // Split the full leaf into two leaves.
        const std::size_t middle =
            node.keys.size() / 2;

        auto right = std::make_unique<Node>(true);

        right->keys.assign(
            std::make_move_iterator(
                node.keys.begin() + middle
            ),
            std::make_move_iterator(node.keys.end())
        );

        right->rowIndices.assign(
            std::make_move_iterator(
                node.rowIndices.begin() + middle
            ),
            std::make_move_iterator(
                node.rowIndices.end()
            )
        );

        node.keys.erase(
            node.keys.begin() + middle,
            node.keys.end()
        );

        node.rowIndices.erase(
            node.rowIndices.begin() + middle,
            node.rowIndices.end()
        );

        // Maintain the linked list of leaf nodes.
        right->next = node.next;
        node.next = right.get();

        Split split{
            right->keys.front(),
            std::move(right)
        };

        return split;
    }

    // Internal-node search uses upper_bound,
    // because an equal separator belongs to
    // the child on its right.
    const auto position = std::upper_bound(
        node.keys.begin(),
        node.keys.end(),
        key,
        lessThan
    );

    const std::size_t childIndex =
        static_cast<std::size_t>(
            position - node.keys.begin()
        );

    auto split = insertRecursive(
        *node.children[childIndex],
        key,
        rowIndex
    );

    if (split) {
        node.children.insert(
            node.children.begin() +
                static_cast<std::ptrdiff_t>(
                    childIndex + 1
                ),
            std::move(split->right)
        );
    }

    rebuildSeparators(node);

    if (node.keys.size() <= maxKeys_) {
        return std::nullopt;
    }

    // Internal nodes split by child pointers.
    const std::size_t middle =
        node.children.size() / 2;

    auto right = std::make_unique<Node>(false);

    for (std::size_t i = middle;
         i < node.children.size();
         ++i) {

        right->children.push_back(
            std::move(node.children[i])
        );
    }

    node.children.erase(
        node.children.begin() + middle,
        node.children.end()
    );

    rebuildSeparators(node);
    rebuildSeparators(*right);

    Split result{
        smallestKey(*right),
        std::move(right)
    };

    return result;
}

void BPlusTree::insert(
    const Value& key,
    std::size_t rowIndex
) {
    if (std::holds_alternative<std::monostate>(key) ||
        std::holds_alternative<double>(key)) {

        throw std::invalid_argument(
            "B+ tree supports non-NULL "
            "INTEGER and TEXT keys."
        );
    }

    auto split = insertRecursive(
        *root_, key, rowIndex
    );

    if (split) {
        auto newRoot = std::make_unique<Node>(false);

        newRoot->children.push_back(
            std::move(root_)
        );

        newRoot->children.push_back(
            std::move(split->right)
        );

        rebuildSeparators(*newRoot);

        root_ = std::move(newRoot);
    }
}

const BPlusTree::Node* BPlusTree::findLeaf(
    const Value& key
) const {
    const Node* node = root_.get();

    while (!node->leaf) {
        const auto position = std::upper_bound(
            node->keys.begin(),
            node->keys.end(),
            key,
            lessThan
        );

        const std::size_t childIndex =
            static_cast<std::size_t>(
                position - node->keys.begin()
            );

        node = node->children[childIndex].get();
    }

    return node;
}

std::vector<std::size_t> BPlusTree::find(
    const Value& key
) const {
    if (empty()) {
        return {};
    }

    const Node* leaf = findLeaf(key);

    const auto position = std::lower_bound(
        leaf->keys.begin(),
        leaf->keys.end(),
        key,
        lessThan
    );

    if (position == leaf->keys.end() ||
        !equalKeys(*position, key)) {

        return {};
    }

    const std::size_t index =
        static_cast<std::size_t>(
            position - leaf->keys.begin()
        );

    return leaf->rowIndices[index];
}

std::vector<std::size_t> BPlusTree::range(
    const Value& minimum,
    const Value& maximum
) const {
    std::vector<std::size_t> result;

    if (empty() || lessThan(maximum, minimum)) {
        return result;
    }

    const Node* leaf = findLeaf(minimum);

    while (leaf != nullptr) {
        for (std::size_t i = 0;
             i < leaf->keys.size();
             ++i) {

            const Value& key = leaf->keys[i];

            if (lessThan(key, minimum)) {
                continue;
            }

            if (lessThan(maximum, key)) {
                return result;
            }

            result.insert(
                result.end(),
                leaf->rowIndices[i].begin(),
                leaf->rowIndices[i].end()
            );
        }

        leaf = leaf->next;
    }

    return result;
}

} // namespace db
