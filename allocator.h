#ifndef allocator_Header
#define allocator_Header 1
#include <stddef.h>
 
typedef enum {
    FIT_FIRST = 0,
    FIT_BEST,
    FIT_WORST
} AllocStrategy;
 
void  allocator_init(AllocStrategy mode);
 
void  allocator_set_strategy(AllocStrategy mode);
 
void  allocator_destroy(void);
 
void* my_malloc (size_t size);

void  my_free   (void*  ptr);

void* my_realloc(void*  ptr, size_t new_size);

void* my_calloc (size_t count, size_t elem_size);
 
#endif
 
