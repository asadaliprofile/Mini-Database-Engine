#ifndef DB_BPLUS_TREE_H
#define DB_BPLUS_TREE_H

#include "db/Value.h"

#include <cstddef>
#include <memory>
#include <optional>
#include <vector>

namespace db {

class BPlusTree {
public:
    explicit BPlusTree(std::size_t maxKeys = 16);

    BPlusTree(const BPlusTree&) = delete;
    BPlusTree& operator=(const BPlusTree&) = delete;

    BPlusTree(BPlusTree&&) noexcept = default;
    BPlusTree& operator=(BPlusTree&&) noexcept = default;

    void insert(const Value& key, std::size_t rowIndex);

    std::vector<std::size_t> find(
        const Value& key
    ) const;

    std::vector<std::size_t> range(
        const Value& minimum,
        const Value& maximum
    ) const;

    bool empty() const noexcept;
    std::size_t uniqueKeyCount() const noexcept;
    std::size_t height() const noexcept;

private:
    struct Node {
        explicit Node(bool isLeaf)
            : leaf(isLeaf) {}

        bool leaf;

        std::vector<Value> keys;

        // Used by leaf nodes.
        std::vector<std::vector<std::size_t>> rowIndices;

        // Used by internal nodes.
        std::vector<std::unique_ptr<Node>> children;

        // Non-owning link to the next leaf.
        Node* next = nullptr;
    };

    struct Split {
        Value separator;
        std::unique_ptr<Node> right;
    };

    std::unique_ptr<Node> root_;
    std::size_t maxKeys_;
    std::size_t uniqueKeys_ = 0;

    std::optional<Split> insertRecursive(
        Node& node,
        const Value& key,
        std::size_t rowIndex
    );

    static const Value& smallestKey(const Node& node);

    static void rebuildSeparators(Node& node);

    const Node* findLeaf(const Value& key) const;
};

} // namespace db

#endif
