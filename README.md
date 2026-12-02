# `simulant` - ruby infector

This project describes a method by which arbitrary compiled
Ruby code can be injected into a select module in order to
alter its behavior. We'll discuss the technical background,
code hijacking and injection techniques, `simulant` - an infector
that's utilizing the aforementioned techniques, and possible future
research.

## Technical Background

To understand `simulant`, we'll need to first review the process by which a
ruby script becomes running code. Ruby is an interpreted, dynamically typed
language. At the center of its official and most common implementation is a
virtual machine called YARV - Yet Another Ruby VM (I guess YARVM doesn't
have the same ring to it). A number of other ruby implementations exist,
however we'll be focusing on YARV for the purposes of this project.

## From script to bytecode
Consider the following script:

```ruby
a = 2
b = 3
puts a + b
```
Despite the script's apparent simplicity, it goes on quite an adventure
before it becomes executable code. Although we invoke the `ruby` interpreter
when running the script, its responsibilities are fairly modest:

```c
static int
rb_main(int argc, char **argv)
{
    RUBY_INIT_STACK;
    ruby_init();
    return ruby_run_node(ruby_options(argc, argv));
}
```
The meat of the implementation lives in the `libruby.so` shared object.
The path through `ruby_options`, among other things, turns the incoming
source code into compiled YARV bytecode, which will be executed in
`ruby_run_node`. We can see the compiled bytecode by passing `--dump=insn`
option to the interpreter:

```
user@linux$ ruby  --dump=insns test.rb
== disasm: #<ISeq:<main>@test.rb:1 (1,0)-(3,10)> (catch: FALSE)
local table (size: 2, argc: 0 [opts: 0, rest: -1, post: 0, block: -1, kw: -1@-1, kwrest: -1])
[ 2] a@0        [ 1] b@1
0000 putobject                2                         (   1)[Li]
0002 setlocal_WC_0            a@0
0004 putobject                3                         (   2)[Li]
0006 setlocal_WC_0            b@1
0008 putself                                            (   3)[Li]
0009 getlocal_WC_0            a@0
0011 getlocal_WC_0            b@1
0013 opt_plus                 <calldata!mid:+, argc:1, ARGS_SIMPLE>[CcCr]
0015 opt_send_without_block   <calldata!mid:puts, argc:1, FCALL|ARGS_SIMPLE>
0017 leave
```

Note the `put*` and `get*` operations: YARV is a stack based virtual
machine, so prior to invoking a method the arguments must be placed on the
stack.

Let's take a look at the bytecode before it's executed. We can accomplish
this by taking a look at the argument to `ruby_run_node`, which in the case
interesting to us is of type `struct rb_iseq_struct`. (`iseq` is shorthand
for "Instruction Sequence" - a very common term throughout the ruby source
code). Together with the nested structs this structure gets pretty complex,
so for brevity we'll only refer to the relevant parts. The actual "sequence"
of instructions appears in the form of an array in
`iseq_struct->body->iseq_encoded`.

To observe the sequence, we can instrument `ruby` with `LD_PRELOAD` and
intercept the call to `ruby_run_node`. The implementation lives in `ruby_preload`
directory.

```
user@linux$ LD_PRELOAD=./ruby_preload/ruby_preload.so ruby test.rb
Running node @0x7f3a204c4f30
	node is executable
[DBG] ISEQ body length: 18
[DBG] ISEQ body type: ISEQ_TYPE_MAIN
0x7f3a3bfcb194
0x00000005
0x7f3a3bfca7b8
0x00000004
0x7f3a3bfcb194
0x00000007
0x7f3a3bfca7b8
0x00000003
0x7f3a3bfcb1d1
0x7f3a3bfca85c
0x00000004
0x7f3a3bfca85c
0x00000003
0x7f3a3bfccba1
0x56166f6991e0
0x7f3a3bfca440
0x56166f6991f0
0x7f3a3bfcbb3b
5
```

Let's make sense of the array members. The indices in the bytecode dump are a
useful hint. We'll correlate the values in the array with the indices in the
bytecode dump and add the missing indices: 

| idx | op | val |
| --- | --- | --- |
| 0000 | `putobject` | `0x7f3a3bfcb194` |
| 0001 | operand | `0x00000005` |
| 0002 | `setlocal_WC_0` | `0x7f3a3bfca7b8` |
| 0003 | operand | `0x00000004` |
| 0004 | `putobject` | `0x7f3a3bfcb194` |
| 0005 | operand | `0x00000007` |
| 0006 | `setlocal_WC_0` | `0x7f3a3bfca7b8` |
| 0007 | operand | `0x00000003` |
| 0008 | `putself` | `0x7f3a3bfcb1d1` |
| 0009 | `getlocal_WC_0` | `0x7f3a3bfca85c` |
| 0010 | operand | `0x00000004` |
| 0011 | `getlocal_WC_0` | `0x7f3a3bfca85c` |
| 0012 | operand | `0x00000003` |
| 0013 | `opt_plus` | `0x7f3a3bfccba1` |
| 0014 | operand | `0x56166f6991e0` |
| 0015 | `opt_send_without_block` | `0x7f3a3bfca440` |
| 0016 | operand | `0x56166f6991f0` |
| 0017 | `leave` | `0x7f3a3bfcbb3b` |

Rather than an opcode, each YARV instruction ends up being a pointer to the
respective handler, followed by zero or more operands. The non-pointer operands
may cause some confusion, for instance `putobject` operands don't appear to
correspond to the static values in the source code. Ruby uses **fixnum**
encoding to represent integers. Fixnum representation is calculated as follows:
`fixnum_n(n) -> 2n + 1`. The lowest bit is set to indicate that the word
represents an integer. Floats are treated similarly with the lowest bit unset.
This allows numbers to fit within the 64 bit boundary, avoiding a need for
separate allocation for the operand. Such encoding allows for very cheap
comparison and type checking operations. Ruby similarly utilizes lower operand
bits to signal other types, such as booleans. In the default case when the
operand can't fit in the 64-bit boundary, it appears as a pointer to a
heap-allocated object and the lower 3 bits are unset.

At this point we have enough information to dynamically modify the instruction
sequence. Let's utilize the same `LD_PRELOAD` library to change the value of
`a` to `10`. We'll add the following snippet to the loop iterating over the
instruction sequence array:

```c
#define to_fixnum(x) ((((uint64_t)x) << 1) | 1)

/* ... */

    // EXAMPLE: modify the first putobject operand
    if (i == 1)
        iseq->body->iseq_encoded[i] = to_fixnum(10);
```

Re-compiling and running we get:

```
user@linux$ LD_PRELOAD=./ruby_preload/ruby_preload.so ruby test.rb
Running node @0x7f7b9e644f30
	node is executable
[DBG] ISEQ body length: 18
[DBG] ISEQ body type: ISEQ_TYPE_MAIN
0x7f7bba146194
0x00000015
0x7f7bba1457b8
0x00000004
0x7f7bba146194
0x00000007
0x7f7bba1457b8
0x00000003
0x7f7bba1461d1
0x7f7bba14585c
0x00000004
0x7f7bba14585c
0x00000003
0x7f7bba147ba1
0x561026b6e1e0
0x7f7bba145440
0x561026b6e1f0
0x7f7bba146b3b
13
```
Success - we've performed basic dynamic modification of an instruction
sequence. Similarly, we can modify the opcode handlers to redirect code
execution to our payload. Past these surgical modifications, this method isn't
exactly convenient (plus `LD_PRELOAD` is lame). Code injection becomes more
interesting if our implant can effortlessly interact with the program
we're modifying. For this, we need to dig deeper.

Ruby compiler has two front ends at the moment: the legacy bison-based parser
and the aptly named Prism parser, which became the default with
`version 3.4.0`. As expected, the parser is responsible for building the AST,
but its final product is actually a doubly linked list representing the entire
program. The base struct for the linked list is as follows:

```c
typedef struct iseq_link_element {
    enum {
        ISEQ_ELEMENT_ANCHOR,
        ISEQ_ELEMENT_LABEL,
        ISEQ_ELEMENT_INSN,
        ISEQ_ELEMENT_ADJUST,
        ISEQ_ELEMENT_TRACE,
    } type;
    struct iseq_link_element *next;
    struct iseq_link_element *prev;
} LINK_ELEMENT;
```

Each type defined in the above enum has a corresponding struct which embeds
`LINK_ELEMENT`. They are `typedef`'ed respectively as `ANCHOR`, `LABEL`, `INSN`,
`ADJUST`, and `TRACE`.

At this point the program has not gone through optimization. Moreover, the
opcode handlers have not been resolved and operands are still symbolic. Our
next instrumentation experiment will involve dumping the entire linked list.

Unlike the flattened iseq array, `libruby` does not expose the linked list to
the calling binary. Getting our hands on it will require patching `libruby`
directly. Various compilation paths converge on a function `iseq_optimize`.

```c
static int iseq_optimize(rb_iseq_t *iseq, LINK_ANCHOR *const anchor);
```

`anchor` is the linked list head, and the time of the call the list is in the
ideal state for us to modify. Unfortunately, `iseq_optimize` symbol is never
exported on production systems, so we'll need to do some program analysis to
find it in the wild. To add to the complexity, since `iseq_optimize` is
statically linked into `libruby`, classic hooking techniques such as `IFUNC`
abuse won't work for us.

## Instrumenting `libruby`

## Injection Techniques

## Hijacking Techniques

## `simulant`

## Future Research and Ideas
* JIT-related fields of an iseq body are a convenient spot for code injection.
  Unfortunately, not every system supports a JIT, so the method won't be as
  portable.
* Constructing mixins to infect objects at runtime.


## References
- Shaughnessy, P. (2013). Ruby under a microscope: Learning Ruby Internals through experiment. No Starch Press.
- Ruby Core Team. (2024, December 25). Ruby 3.4.0 released. Ruby Programming Language. https://www.ruby-lang.org/en/news/2024/12/25/ruby-3-4-0-released/
- Ruby (Ruby Programming Language Organization). (n.d.). The ruby programming language. GitHub. Retrieved December 1, 2026, from https://github.com/ruby/ruby
