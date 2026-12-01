# `simulant` - ruby infector

This project describes a method by which arbitrary compiled
Ruby code can be injected into a select module in order to
alter its behavior. We'll discuss the technical background,
code hijacking and injection techniques, `simulant` - an infector
that's ustilizing the aforementioned techniques, and possible future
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
`ruby_run_node`. We can see the compiled bytecode by passing `--dump-insn`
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

Let's take a look at what the bytecode looks like before it's executed.
To accomplish this, we can instrument `ruby` with `LD_PRELOAD` and intercept
the call to `ruby_run_node`. The implementation lives in `ruby_preload`
directory.

Source code -> AST -> ISEQ linked list -> flattened array


## Injection Techniques

## Hijacking Techniques

## `simulant`

## Future Research

## References
Shaughnessy, P. (2013). Ruby under a microscope: Learning Ruby Internals through experiment. No Starch Press. 

