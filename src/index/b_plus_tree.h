
#pragma once

#include <bits/stdc++.h>

using namespace std;

// A B+ tree stores actual key-value pairs in leaf nodes.
// Internal nodes only guide searches toward the correct leaf.
template <typename Key, typename Value, size_t ORDER = 4>
class BPlusTree {
private:
    // Every node is either an internal node or a leaf node.
    struct Node {
        bool isLeaf;

        // Keys are sorted in ascending order.
        vector<Key> keys;

        // Internal nodes use children to navigate the tree.
        vector<Node*> children;

        // Leaf nodes store the actual values.
        vector<Value> values;

        // Leaf nodes are linked for efficient ordered traversal.
        Node* next;

        explicit Node(bool leaf)
            : isLeaf(leaf), next(nullptr) {}
    };

    Node* root = nullptr;

    // Returns the leaf node where a key should be located.
    Node* findLeaf(const Key& key) const {
        Node* current = root;

        while (current != nullptr && !current->isLeaf) {
            size_t index = 0;

            // Move right while the search key reaches a separator.
            while (index < current->keys.size() &&
                   key >= current->keys[index]) {
                index++;
            }

            current = current->children[index];
        }

        return current;
    }

    // Inserts a key-value pair into a leaf node.
    bool insertIntoLeaf(
        Node* leaf,
        const Key& key,
        const Value& value
    ) {
        auto position = lower_bound(
            leaf->keys.begin(),
            leaf->keys.end(),
            key
        );

        size_t index = position - leaf->keys.begin();

        // Duplicate keys are not allowed.
        if (position != leaf->keys.end() && *position == key) {
            return false;
        }

        leaf->keys.insert(position, key);
        leaf->values.insert(
            leaf->values.begin() + index,
            value
        );

        return true;
    }

    // Splits a full leaf node into two leaf nodes.
    void splitLeaf(Node* leaf) {
        Node* right = new Node(true);

        size_t middle = (leaf->keys.size() + 1) / 2;

        // Move the larger half into the new leaf.
        right->keys.assign(
            leaf->keys.begin() + middle,
            leaf->keys.end()
        );

        right->values.assign(
            leaf->values.begin() + middle,
            leaf->values.end()
        );

        leaf->keys.resize(middle);
        leaf->values.resize(middle);

        // Preserve the linked list of leaf nodes.
        right->next = leaf->next;
        leaf->next = right;

        // Promote the first key of the right leaf.
        insertIntoParent(leaf, right->keys.front(), right);
    }

    // Inserts a separator key into an internal parent.
    void insertIntoParent(
        Node* left,
        const Key& separator,
        Node* right
    ) {
        // Splitting the root creates a new root.
        if (left == root) {
            Node* newRoot = new Node(false);

            newRoot->keys.push_back(separator);
            newRoot->children.push_back(left);
            newRoot->children.push_back(right);

            root = newRoot;
            return;
        }

        Node* parent = findParent(root, left);

        if (parent == nullptr) {
            throw runtime_error("Could not find B+ tree parent");
        }

        // Find the position occupied by the left child.
        auto childPosition = find(
            parent->children.begin(),
            parent->children.end(),
            left
        );

        size_t index = childPosition - parent->children.begin();

        parent->keys.insert(
            parent->keys.begin() + index,
            separator
        );

        parent->children.insert(
            parent->children.begin() + index + 1,
            right
        );

        // Split an internal node if it exceeds its key capacity.
        if (parent->keys.size() >= ORDER) {
            splitInternal(parent);
        }
    }

    // Finds the parent of a particular node.
    Node* findParent(Node* current, Node* target) const {
        if (current == nullptr || current->isLeaf) {
            return nullptr;
        }

        for (Node* child : current->children) {
            if (child == target) {
                return current;
            }
        }

        for (Node* child : current->children) {
            Node* result = findParent(child, target);

            if (result != nullptr) {
                return result;
            }
        }

        return nullptr;
    }

    // Splits an internal node and promotes its middle key.
    void splitInternal(Node* node) {
        Node* right = new Node(false);

        size_t middle = node->keys.size() / 2;
        Key promotedKey = node->keys[middle];

        right->keys.assign(
            node->keys.begin() + middle + 1,
            node->keys.end()
        );

        right->children.assign(
            node->children.begin() + middle + 1,
            node->children.end()
        );

        node->keys.resize(middle);
        node->children.resize(middle + 1);

        insertIntoParent(node, promotedKey, right);
    }

    // Recursively frees all allocated nodes.
    void destroy(Node* node) {
        if (node == nullptr) {
            return;
        }

        for (Node* child : node->children) {
            destroy(child);
        }

        delete node;
    }

public:
    // Creates an empty B+ tree.
    BPlusTree() : root(nullptr) {}

    // Release all nodes when the tree is destroyed.
    ~BPlusTree() {
        destroy(root);
    }

    // Prevent accidental shallow copies of the tree.
    BPlusTree(const BPlusTree&) = delete;
    BPlusTree& operator=(const BPlusTree&) = delete;
    
    // Inserts a new key-value pair.
    bool insert(const Key& key, const Value& value) {
        if (root == nullptr) {
            root = new Node(true);
            return insertIntoLeaf(root, key, value);
        }

        Node* leaf = findLeaf(key);

        if (!insertIntoLeaf(leaf, key, value)) {
            return false;
        }

        // ORDER is the maximum number of keys allowed in a node.
        if (leaf->keys.size() >= ORDER) {
            splitLeaf(leaf);
        }

        return true;
    }

    // Searches for a key and returns its associated value.
    bool search(const Key& key, Value& result) const {
        Node* leaf = findLeaf(key);

        if (leaf == nullptr) {
            return false;
        }

        auto position = lower_bound(
            leaf->keys.begin(),
            leaf->keys.end(),
            key
        );

        if (position == leaf->keys.end() || *position != key) {
            return false;
        }

        size_t index = position - leaf->keys.begin();

        result = leaf->values[index];
        return true;
    }

    // Prints all keys in sorted order using linked leaves.
    void printAll() const {
        if (root == nullptr) {
            cout << "B+ tree is empty.\n";
            return;
        }

        Node* current = root;

        // Find the leftmost leaf.
        while (!current->isLeaf) {
            current = current->children.front();
        }

        // Follow the linked leaf nodes.
        while (current != nullptr) {
            for (const Key& key : current->keys) {
                cout << key << ' ';
            }

            current = current->next;
        }

        cout << '\n';
    }
};
