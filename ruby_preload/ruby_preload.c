#include <stdio.h>
#include <string.h>
#include <dlfcn.h>

#include "ruby_preload.h"

int (*real_ruby_run_node)(void *n);
int (*real_ruby_executable_node)(void *n, int *status);
int (*real_ruby_init_stack)(void *addr);

void *G_STACK_ADDR = NULL;

//int (*real_rb_vm_insn_addr2insn)(VALUE addr);
//void **(*real_rb_vm_get_insns_address_table)(void);

// iseqw_to_a is a useful function for detecting when a file of interest
// has been loaded. prolly not useful for the final product, but we can
// always get file info from an iseq
//
// Actually, this is an iseq method. Perhaps I'm underestimating just
// how much can be done in Ruby. The binary virus can be responsible for
// peristing and ensuring that arbitrary ruby code is always executed.
//
//
// First experiment: implement 0 natively. 
//   * PT_NOTE -> PT_LOAD
//   * Relocation/symbol hijacking or inline?
//   * Might be worth writing in assembly from the beginning
//   * Wait shouldn't the infector be written in Ruby? lol
//
// Yarb loading:
//   * No need to carry an entire ibf with. Trace how an ibf gets loaded and
//     use the mechanism directly.
//
//   * libruby virus which will can load an execute a script compiled to yarb
//   * Hijacking point will be ruby_run_node
//   * 0: print out the entire virus in base64
//   * 1: print out first few words if an iseq body
//   * 2: print out iseq body info (invoke iseq routines)
//   * 3: execute only when a specific module is present in the iseq body
//   * x: implement native routines in the virus, callable from the
//        yarb payload
//   * y: implement a return mechanism by which the yarb paylod can communicate
//        with the native virus
//   * z: at the propagation event, the ruby script can modify both the native 
//        and yarb payloads? fun.
//
// At this point the native part of the virus is done. The propagation logic
// should be written in Ruby.
//
static void build_string(struct RString *rstr, VALUE flags, VALUE klass)
{
    rstr->basic.flags = flags;
    rstr->basic.klass = klass;
    memcpy(rstr->as.embed.ary, "sandwich\n", strlen("sandwich\n"));
    rstr->len = strlen("sandwich\n");
}

static void dump(uint8_t *mem, size_t len)
{
    for (int i = 0; i < len; i++) {
        if (i && !(i % 16))
            putchar('\n');
        printf("%02x ", mem[i]);
    }
    putchar('\n');
}

void ruby_init_stack(void *addr)
{
    real_ruby_init_stack = dlsym(RTLD_NEXT, "ruby_init_stack");
    G_STACK_ADDR = addr;
    printf("Ruby stack: %p\n", addr);
    real_ruby_init_stack(addr);
}

int ruby_run_node(void *n)
{
    real_ruby_run_node = dlsym(RTLD_NEXT, "ruby_run_node");
    real_ruby_executable_node = dlsym(RTLD_NEXT, "ruby_executable_node");
    int status = 0;
    unsigned int i;
    printf("Running node @%p\n", n);
    if (!real_ruby_executable_node(n, &status)) {
        printf("\tnode is not executable\n");
        goto end;
    }

    printf("\tnode is executable\n");

    struct rb_iseq_struct *iseq = (struct rb_iseq_struct *)n;

    VALUE minus;
    printf("[DBG] ISEQ body length: %u\n", iseq->body->iseq_size);
    printf("[DBG] ISEQ body type: %s\n", rb_iseq_type_str[iseq->body->type]);
    for (i=0; i < iseq->body->iseq_size; i++) {
        if (i == 4)
            minus = iseq->body->iseq_encoded[i];

        if (i == 12)
            iseq->body->iseq_encoded[i] = minus;

        if (i == 18) {
            struct RString *rbstr = (struct RString *) iseq->body->iseq_encoded[i];
            if (RSTRING_IS_EMBEDDED(rbstr->basic.flags)) {
            printf("Found embedded string of len %ld: %s\n",
                   rbstr->len, rbstr->as.embed.ary);
            } else {
            printf("Found heap string of len %ld: %s\n",
                   rbstr->len, rbstr->as.heap.ptr);
            }
            printf("Flags: %016lx\n", rbstr->basic.flags);
            printf("Klass: %016lx\n", rbstr->basic.klass);
            uint8_t buff[sizeof(struct RString) + 0x20];
            build_string((struct RString*)buff, rbstr->basic.flags, rbstr->basic.klass);
            iseq->body->iseq_encoded[i] = (VALUE)buff;
        }

        printf("%04d: %016lx\n", i, iseq->body->iseq_encoded[i]);
        if (iseq->body->iseq_encoded[i] > 0x500000000000)
            dump((uint8_t *)iseq->body->iseq_encoded[i], 0x10);
        // int opcode = real_rb_vm_insn_addr2insn(iseq->body->iseq_encoded[i++]);
        //
        // printf("OPCODE: %08x\n", opcode);
    }

end:
    return real_ruby_run_node(n);
}
