/******************************************************************************

Welcome to GDB Online.
GDB online is an online compiler and debugger tool for C, C++, Python, Java, PHP, Ruby, Perl,
C#, OCaml, VB, Swift, Pascal, Fortran, Haskell, Objective-C, Assembly, HTML, CSS, JS, SQLite, Prolog.
Code, Compile, Run and Debug online from anywhere in world.

*******************************************************************************/
#include <iostream>
#include <cstring>
#include "allocator.h"
int main()
{
    std::cout<<"Hello World\n";
    allocator_init(FIT_WORST);
    void *ptr = my_malloc(16);
    std::cout<<"ptr is "<<ptr<<"\n";
    void *ptr2 = my_malloc(32);
    std::cout<<"ptr2 is "<<ptr2<<"\n";
    std::cout<<"ptr2-ptr1 is "<<(void *)((char *)ptr2-(char *)ptr)<<"\n";
    char *ptr3 = (char *)my_calloc(4,50);
    strcpy(ptr3, "Hello, this is my_calloc");
    std::cout<<"ptr3 string :: "<<ptr3<<"\n";
    ptr3 = (char *)my_realloc(ptr3, 210);
    strcpy(ptr3, "Hello, this is my_calloc with realloc");
    std::cout<<"ptr3 string after realloc :: "<<ptr3<<"\n";
    my_free(ptr);
    my_free(ptr2);
    my_free(ptr3);
    allocator_destroy();
    return 0;
}
