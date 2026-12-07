#pragma once
#include <iostream>
#include <string>
#include <utility>
#include <memory>
#include <cstdint>
#include <new>
#include <stdexcept>

struct NodeChar {
    char* my;
    NodeChar* next;
    NodeChar(char* my):my(my),next(nullptr){}
};

struct PoolState {
    static const size_t POOLSIZE = 1024 * 1024;
    NodeChar* head_start; // for destructor
    size_t size;
    char* start;
    char* current;
    char* end;
    void* free_head;
    PoolState(size_t bytes = POOLSIZE) :
        start(reinterpret_cast<char*>(::operator new(bytes))), size(bytes), current(start), free_head(nullptr),end(start+size) {
        head_start = new NodeChar(start);
    }
    ~PoolState() {
        NodeChar* tmp = head_start;
        while (head_start) {
           NodeChar* current = tmp->next;
           ::operator delete(tmp->my);
           delete tmp;
           tmp = current;
        }
        head_start = nullptr;
    }
    void add_block() {
        char* new_start = reinterpret_cast<char*>(::operator new(POOLSIZE));
        NodeChar* new_next = new NodeChar(new_start);
        head_start->next = new_next;head_start = head_start->next;
        start = new_start;current = new_start;size = POOLSIZE;end = start + size;
    }
};

template <class T>
class FastAllocator {
public:
    std::shared_ptr<PoolState> pointer;
    using value_type = T;

    FastAllocator(size_t bytes = 1024 * 1024) {
        pointer = std::make_shared<PoolState>(bytes);
    }

    template <class U>
    FastAllocator(FastAllocator<U>& other) {
        (*this).pointer = other.pointer;
    }

    template <typename... Args>
    void construct(T* ptr, Args&&... args) {
        new(ptr) T(std::forward<Args>(args)...);
    }

    template <class U>
    void destroy(U* pointer) {
        pointer->~U();
    }
    T* allocate(size_t cnt) {
        if (cnt == 1 && pointer->free_head) {
            T* res = reinterpret_cast<T*>(pointer->free_head);
            pointer->free_head = *reinterpret_cast<void**>(pointer->free_head);
            return res;
        }
        if (pointer->current + sizeof(T) * cnt > pointer->end) { pointer->add_block(); }
        T* res = reinterpret_cast<T*>(pointer->current);
        pointer->current += sizeof(T) * cnt;
        return res;
    }

    void deallocate(T* ptr, size_t) {
        *reinterpret_cast<void**>(ptr) = pointer->free_head;
        pointer->free_head = ptr;
    }
    bool operator==(const FastAllocator& other)const {
        return (this->pointer->start == other.pointer->start);
    }
    bool operator!=(const FastAllocator& other) {
        return !((*this) == other);
    }

};

// надо обговорить что будем хранитть в листах
struct Value {
    int var;
};
///////////////

enum class NodeType : uint8_t { Node4, Node16, Node48, Node256, Leaf };

struct Node4 {
    uint8_t type : 3; // 3 bits 
    uint8_t prefix_len : 5; // 5 bits
    char prefix[8];
    char keys[4];
    void* child[4];
    uint8_t count;
    Node4() :prefix{}, keys{} {
        prefix_len = 0;
        type = 0;
        count = 0;
        std::fill(std::begin(child), std::end(child), nullptr);
    }
    bool isFull() { return count == 4; }
};
struct Node16 {
    uint8_t type : 3; // 3 bits 
    uint8_t prefix_len : 5; // 5 bits
    char prefix[8];
    char keys[16];
    void* child[16];
    uint8_t count;
    Node16() :prefix{}, keys{} {
        count = 0;
        prefix_len = 0;
        type = 1;
        std::fill(std::begin(child), std::end(child), nullptr);
    }
    Node16(const Node4& node):Node16() {
        prefix_len = node.prefix_len;count = node.count;
        std::copy(std::begin(node.prefix), std::end(node.prefix),std::begin(prefix));
        std::copy(std::begin(node.keys), std::end(node.keys), std::begin(keys));
        std::copy(std::begin(node.child), std::end(node.child), std::begin(child));
    }
    bool isFull() { return count == 16; }
};
struct Node48 {
    uint8_t type : 3; // 3 bits 
    uint8_t prefix_len : 5; // 5 bits
    char prefix[8];
    char childIndex[256]; //ficha 48node
    void* child[48];
    uint8_t count;
    Node48() :prefix{}, childIndex{} {
        prefix_len = 0;
        count = 0;
        type = 2;
        std::fill(std::begin(child), std::end(child), nullptr);
    }
    Node48(const Node16& node) :Node48() {
        prefix_len = node.prefix_len;count = node.count;
        for (uint8_t i = 0;i < 16;++i) { // по инндексу из таблицы ASCII пишем номер ребенка
            uint8_t simbol = static_cast<uint8_t>(node.keys[i]);
            childIndex[simbol] = i;
        }
        std::copy(std::begin(node.child), std::end(node.child), std::begin(child));
        std::copy(std::begin(node.prefix), std::end(node.prefix), std::begin(prefix));
    }
    bool isFull() { return count == 48; }
};
struct Node256 {
    uint8_t type : 3; // 3 bits 
    uint8_t prefix_len : 5; // 5 bits
    char prefix[8];
    void* child[256];
    Node256() :prefix{} {
        prefix_len = 0;
        type = 3;
        std::fill(std::begin(child), std::end(child), nullptr);
    }
    Node256(const Node48& node) :Node256() {
        prefix_len = node.prefix_len;
        std::copy(std::begin(node.prefix), std::end(node.prefix), std::begin(prefix));
        std::copy(std::begin(node.child), std::end(node.child), std::begin(child));
    }
};
struct Leaf {
    NodeType type;
    Value value;
    Leaf():type(NodeType::Leaf),value(Value()){}
};
NodeType getType(void* node) {
    NodeType* type = reinterpret_cast<NodeType*>(node);
    return (*type);
}
void Node4_add_child(Node4* node,void* child ,char letter) {
    if (node->isFull()) { throw std::logic_error("node full"); }
    uint8_t index = node->count;
    if (index != 0) {
        do { //сдвигаем буквы для лексикографического порядка
            node->keys[index] = node->keys[index - 1];
            node->child[index] = node->child[index - 1];
            index--;
        } while (letter < node->keys[index - 1] && index > 0);
    }
    node->keys[index] = letter;
    node->child[index] = child;
    node->count++;
}
void Node16_add_child(Node16* node, void* child, char letter) {
    if (node->isFull()) { throw std::logic_error("node full"); }
    uint8_t index = node->count;
    if (index != 0) {
        do { //сдвигаем буквы для лексикографического порядка
            node->keys[index] = node->keys[index - 1];
            node->child[index] = node->child[index - 1];
            index--;
        } while (index > 0 && letter < node->keys[index - 1]);
    }
    node->keys[index] = letter;
    node->child[index] = child;
    node->count++;
}
void Node48_add_child(Node48* node, void* child, char letter) {
    if (node->isFull()) { throw std::logic_error("node full"); }
    uint8_t index = static_cast<uint8_t>(static_cast<unsigned char>(letter));
    node->childIndex[index] = node->count;
    node->child[node->count++] = child;
}
void Node256_add_child(Node256* node, void* child, char letter) {
    uint8_t index = static_cast<uint8_t>(static_cast<unsigned char>(letter));
    if (node->child[index]) { throw std::logic_error("this element already exist"); }
    node->child[index] = child;
}
void Node_add_child(void* node, void* child, char letter) {
    NodeType type = getType(node);
    switch (type) {
    case NodeType::Node4: { Node4_add_child(reinterpret_cast<Node4*>(node), child, letter);break;}
    case NodeType::Node16: { Node16_add_child(reinterpret_cast<Node16*>(node), child, letter);break; }
    case NodeType::Node48: { Node48_add_child(reinterpret_cast<Node48*>(node), child, letter);break; }
    case NodeType::Node256: { Node256_add_child(reinterpret_cast<Node256*>(node), child, letter);break; }
    default:throw std::logic_error("leaf doesn`t can add child");
    }
}
