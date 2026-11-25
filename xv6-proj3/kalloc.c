// Physical memory allocator, intended to allocate
// memory for user processes, kernel stacks, page table pages,
// and pipe buffers. Allocates 4096-byte pages.

#include "types.h"
#include "defs.h"
#include "param.h"
#include "memlayout.h"
#include "mmu.h"
#include "spinlock.h"

void freerange(void *vstart, void *vend);
extern char end[]; // first address after kernel loaded from ELF file
                   // defined by the kernel linker script in kernel.ld

struct run {
  struct run *next;
};

struct {
  struct spinlock lock;
  int use_lock;
  struct run *freelist;
} kmem;

struct {
  int num_free_pages;
  uint refcount[PHYSTOP >> PGSHIFT];
} pmem;

// Initialization happens in two phases.
// 1. main() calls kinit1() while still using entrypgdir to place just
// the pages mapped by entrypgdir on free list.
// 2. main() calls kinit2() with the rest of the physical pages
// after installing a full page table that maps them on all cores.
void
kinit1(void *vstart, void *vend)
{
  initlock(&kmem.lock, "kmem");
  kmem.use_lock = 0;
  freerange(vstart, vend);
}

void
kinit2(void *vstart, void *vend)
{
  freerange(vstart, vend);
  kmem.use_lock = 1;
  memset(&pmem.refcount, 0, sizeof(uint) * (PHYSTOP >> PGSHIFT));
  pmem.num_free_pages = 0;
}

void
freerange(void *vstart, void *vend)
{
  char *p;
  p = (char*)PGROUNDUP((uint)vstart);
  for(; p + PGSIZE <= (char*)vend; p += PGSIZE)
    kfree(p);
}
//PAGEBREAK: 21
// Free the page of physical memory pointed at by v,
// which normally should have been returned by a
// call to kalloc().  (The exception is when
// initializing the allocator; see kinit above.)
void
kfree(char *v)
{
  struct run *r;

  if((uint)v % PGSIZE || v < end || V2P(v) >= PHYSTOP)
    panic("kfree");

 //a page may be shared by several processes, so only free it when its refcount reaches 0

  if(kmem.use_lock)
    acquire(&kmem.lock);

  if(pmem.refcount[V2P(v) >> PGSHIFT] > 0) 
    pmem.refcount[V2P(v) >> PGSHIFT]--; // Decrement the reference count for the page

  if(pmem.refcount[V2P(v) >> PGSHIFT] > 0) {
    if(kmem.use_lock)
      release(&kmem.lock);
    return; // If the reference count is still greater than 0, do not free the page and return early
  }

  memset(v, 1, PGSIZE); // Fill with junk to catch dangling refs.
    
  r = (struct run*)v;
  r->next = kmem.freelist;
  kmem.freelist = r;

  pmem.num_free_pages++;

  if(kmem.use_lock)
    release(&kmem.lock);
}

// Allocate one 4096-byte page of physical memory.
// Returns a pointer that the kernel can use.
// Returns 0 if the memory cannot be allocated.
char*
kalloc(void)
{
  struct run *r;

  if(kmem.use_lock)
    acquire(&kmem.lock);
  r = kmem.freelist;
  if(r){
    kmem.freelist = r->next;
    pmem.refcount[V2P((char*)r) >> PGSHIFT] = 1; // Set the reference count to 1 for the allocated page
  }

  pmem.num_free_pages--;

  if(kmem.use_lock)
    release(&kmem.lock);
  return (char*)r;
}

int
freemem(void)
{
  return pmem.num_free_pages;
}

uint
get_refcount(uint pa)
{
  uint count; // Variable to hold the reference count

  if(kmem.use_lock) // Acquire the lock if use_lock is set
    acquire(&kmem.lock);
  count = pmem.refcount[pa >> PGSHIFT]; // Get the reference count for the given physical address
  if(kmem.use_lock)
    release(&kmem.lock); // Release the lock if it was acquired
  return count;
}

void
inc_refcount(uint pa)
{
  if(kmem.use_lock) // Acquire the lock if use_lock is set
    acquire(&kmem.lock);
  pmem.refcount[pa >> PGSHIFT]++; // Increment the reference count for the given physical address
  if(kmem.use_lock)
    release(&kmem.lock); // Release the lock if it was acquired
}

void  
dec_refcount(uint pa)
{
  if(kmem.use_lock) // Acquire the lock if use_lock is set
    acquire(&kmem.lock);
  pmem.refcount[pa >> PGSHIFT]--; // Decrement the reference count for the given physical address
  if(kmem.use_lock)
    release(&kmem.lock); // Release the lock if it was acquired
}
