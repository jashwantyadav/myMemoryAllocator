#include "allocator.h"
#include <memory>
#include <cstddef>
#include <cstring>      
#include <cassert>
#include <unistd.h>
 
static constexpr std::size_t ALIGNMENT = 8;
 
inline std::size_t align_up(std::size_t n) {
    return (n + ALIGNMENT - 1) & ~(ALIGNMENT - 1);
}
 
struct BlockHeader {
    std::size_t  size;        
    bool         is_free;     
    BlockHeader* next;       
    BlockHeader* prev;        
    BlockHeader* next_free;   
    BlockHeader* prev_free;  
 
    static constexpr std::size_t hdr_size() {
        return sizeof(BlockHeader);
    }
 
    void* user_ptr() {
        return reinterpret_cast<char*>(this) + hdr_size();
    }
 
    static BlockHeader* from_user_ptr(void* ptr) {
        return reinterpret_cast<BlockHeader*>(
            reinterpret_cast<char*>(ptr) - hdr_size());
    }
 
    char* end() {
        return reinterpret_cast<char*>(this) + hdr_size() + size;
    }
};
 
static constexpr std::size_t MIN_BLOCK = BlockHeader::hdr_size() + ALIGNMENT;
 
//////////////////////////////////////////////////////////
 
class IFitStrategy {
public:
    virtual ~IFitStrategy() = default;
 
    virtual BlockHeader* find(BlockHeader* free_head,
                              std::size_t  size) = 0;
 
    virtual const char* name() const = 0;
};
 
class FirstFit : public IFitStrategy {
public:
    BlockHeader* find(BlockHeader* head, std::size_t  size) override {
        for (BlockHeader* b = head; b; b = b->next_free){
            if (b->size >= size)
                return b;
        }
        return nullptr;
    }
    const char* name() const override { 
        return "FirstFit"; 
    }
};
 
class BestFit : public IFitStrategy {
public:
    BlockHeader* find(BlockHeader* head, std::size_t  size) override {
        BlockHeader* best = nullptr;
        for (BlockHeader* b = head; b; b = b->next_free) {
            if (b->size >= size) {
                if (!best || b->size < best->size)
                    best = b;
            }
        }
        return best;
    }
    const char* name() const override { 
        return "BestFit"; 
    }
};
 
class WorstFit : public IFitStrategy {
public:
    BlockHeader* find(BlockHeader* head,
                      std::size_t  size) override {
        BlockHeader* worst = nullptr;
        for (BlockHeader* b = head; b; b = b->next_free) {
            if (b->size >= size) {
                if (!worst || b->size > worst->size)
                    worst = b;
            }
        }
        return worst;
    }
    const char* name() const override { 
        return "WorstFit"; 
    }
};
 
///////////////////////////////////////////////////////
 
class FreeList {
public:
    FreeList() : head_(nullptr) {}
 
    BlockHeader* head() const { 
        return head_; 
    }
 
    void insert(BlockHeader* b) {
        b->next_free = head_;
        b->prev_free = nullptr;
        if (head_) head_->prev_free = b;
        head_      = b;
        b->is_free = true;
    }
 
    void remove(BlockHeader* b) {
        if (b->prev_free) 
            b->prev_free->next_free = b->next_free;
        else             
            head_ = b->next_free;
        if (b->next_free) 
            b->next_free->prev_free  = b->prev_free;
        b->next_free = nullptr;
        b->prev_free = nullptr;
        b->is_free   = false;
    }
 
    void clear() { 
        head_ = nullptr; 
    }
 
  
    bool empty() { 
        return head_ == nullptr; 
    }
 
private:
    BlockHeader* head_;
};
 
////////////////////////////////////////////////////
 
static constexpr std::size_t GROW_SIZE = 4 * 1024 * 1024; // 4 MB
 
class HeapRegion {
public:
    HeapRegion() : heap_start_(nullptr), last_block_(nullptr) {}
 
    BlockHeader* grow(std::size_t min_needed, FreeList& free_list) {
 
        std::size_t grow_bytes = align_up(
            min_needed + BlockHeader::hdr_size() > GROW_SIZE
                ? min_needed + BlockHeader::hdr_size()
                : GROW_SIZE);
 
        void* old_brk = sbrk(static_cast<intptr_t>(grow_bytes));
        if (old_brk == reinterpret_cast<void*>(-1)) 
            return nullptr;
        
        if (last_block_ && last_block_->is_free) {
            free_list.remove(last_block_);
            last_block_->size += grow_bytes;
            free_list.insert(last_block_);
            return last_block_;
        }
 
        if (!heap_start_) 
            heap_start_ = old_brk;
 
        BlockHeader* b = reinterpret_cast<BlockHeader*>(old_brk);
        b->size      = grow_bytes - BlockHeader::hdr_size();
        b->is_free   = false;   
        b->next_free = nullptr;
        b->prev_free = nullptr;
 
        b->prev = last_block_;
        b->next = nullptr;
        if (last_block_) 
            last_block_->next = b;
        last_block_ = b;
 
        free_list.insert(b);
        return b;
    }
 
    void update_last(BlockHeader* b) {
        if (!b->next) 
            last_block_ = b;
    }
 
    BlockHeader* last_block()  const { 
        return last_block_;  
    }
    
    void* heap_start()  const { 
        return heap_start_;  
    }
 
private:
    void*        heap_start_;   
    BlockHeader* last_block_;   
};
 
//////////////////////////////////////////////////
 
class MemoryAllocator {
public:
 
    MemoryAllocator(std::unique_ptr<IFitStrategy> strategy) 
        : strategy_(std::move(strategy)) {}
 
    void set_strategy(std::unique_ptr<IFitStrategy> s) {
        strategy_ = std::move(s);
    }
 
    const char* strategy_name() const { 
        return strategy_->name(); 
    }
 
    void* malloc(std::size_t size) {
        if (!size) return nullptr;
 
        const std::size_t aligned_size = align_up(size);
 
        BlockHeader* b = find_or_grow(aligned_size);
        if (!b) 
            return nullptr;
 
        free_list_.remove(b);
        split(b, aligned_size);
 
        return b->user_ptr();
    }
 
    void free(void* ptr) {
        if (!ptr) return;
 
        BlockHeader* b = BlockHeader::from_user_ptr(ptr);
        free_list_.insert(b);
        coalesce(b);
    }
 
 
    void* calloc(std::size_t count, std::size_t elem_size) {
        const std::size_t total = count * elem_size;
        void* p = malloc(total);
        if (p) 
            std::memset(p, 0, total);
        return p;
    }
 
    void* realloc(void* ptr, std::size_t new_size) {
        if (!ptr)     
            return malloc(new_size);

        if (!new_size){ 
            free(ptr); 
            return nullptr; 
        }
 
        BlockHeader* b           = BlockHeader::from_user_ptr(ptr);
        const std::size_t needed = align_up(new_size);
 
        if (b->size >= needed) {
            split(b, needed);
            return ptr;
        }
 
        if (b->next && b->next->is_free) {
            const std::size_t combined =
                b->size + BlockHeader::hdr_size() + b->next->size;
            if (combined >= needed) {
                free_list_.remove(b->next);
                absorb_next(b);
                split(b, needed);
                return ptr;
            }
        }
 
        void* np = malloc(new_size);
        if (!np) 
            return nullptr;
        std::memcpy(np, ptr, b->size);
        free(ptr);
        return np;
    }
 
 
private:
    BlockHeader* find_or_grow(std::size_t size) {
        BlockHeader* b = strategy_->find(free_list_.head(), size);
        if (b) 
            return b;
 
        b = heap_.grow(size, free_list_);
        return b; 
    }
 
    void split(BlockHeader* b, std::size_t size) {
        if (b->size < size + MIN_BLOCK) return;
 
        
        BlockHeader* buddy = reinterpret_cast<BlockHeader*>(
            reinterpret_cast<char*>(b->user_ptr()) + size);
 
        buddy->size      = b->size - size - BlockHeader::hdr_size();
        buddy->is_free   = false;   
        buddy->next_free = nullptr;
        buddy->prev_free = nullptr;
 
      
        buddy->next = b->next;
        buddy->prev = b;
        if (b->next) b->next->prev = buddy;
        b->next = buddy;
        b->size = size;
 
       
        heap_.update_last(buddy);
 
        free_list_.insert(buddy);
    }
 
 
    void absorb_next(BlockHeader* b) {
        BlockHeader* nx = b->next;
        b->size += BlockHeader::hdr_size() + nx->size;
        b->next  = nx->next;
        if (nx->next) nx->next->prev = b;
        heap_.update_last(b);
    }
 
    void coalesce(BlockHeader* b) {
        if (b->next && b->next->is_free) {
            free_list_.remove(b->next);
            absorb_next(b);
        }
 
        if (b->prev && b->prev->is_free) {
            BlockHeader* pv = b->prev;
            free_list_.remove(b);
            free_list_.remove(pv);
 
            pv->size += BlockHeader::hdr_size() + b->size;
            pv->next  = b->next;
            if (b->next) b->next->prev = pv;
            heap_.update_last(pv);
 
            free_list_.insert(pv);
        }
    }
 
    BlockHeader* first_block() const {
        if (!heap_.heap_start()) 
            return nullptr;
        return reinterpret_cast<BlockHeader*>(heap_.heap_start());
    }
 
    std::unique_ptr<IFitStrategy> strategy_;
    FreeList                      free_list_;
    HeapRegion                    heap_;
};
 
////////////////////////////////////////////////////////
 
static MemoryAllocator* g_allocator = nullptr;
 
static std::unique_ptr<IFitStrategy> make_strategy(AllocStrategy mode) {
    switch (mode) {
        case FIT_BEST:  return std::make_unique<BestFit>();
        case FIT_WORST: return std::make_unique<WorstFit>();
        default:        return std::make_unique<FirstFit>();
    }
}
 
void allocator_init(AllocStrategy mode) {
    if (g_allocator) return;
    g_allocator = new MemoryAllocator(make_strategy(mode));
}
 
void allocator_set_strategy(AllocStrategy mode) {
    if (g_allocator)
        g_allocator->set_strategy(make_strategy(mode));
}
 
void allocator_destroy() {
    delete g_allocator;
    g_allocator = nullptr;
}
 
void* my_malloc(size_t size) {
    return g_allocator ? g_allocator->malloc(size) : nullptr;
}
 
void my_free(void* ptr) {
    if (g_allocator) g_allocator->free(ptr);
}
 
void* my_realloc(void* ptr, size_t new_size) {
    return g_allocator ? g_allocator->realloc(ptr, new_size) : nullptr;
}
 
void* my_calloc(size_t count, size_t elem_size) {
    return g_allocator ? g_allocator->calloc(count, elem_size) : nullptr;
}
