# Luau

The script engine of AR mods (armod/). Luau 0.751, from https://github.com/luau-lang/luau
(luau-0.751.tar.gz), MIT: LICENSE.txt, and lua_LICENSE.txt for the parts that come from Lua.

Only what runs a script from its source is here: VM, Compiler, Ast, Bytecode, Common. Unchanged but for one
thing, marked "fpvOS:" in VM/src/ldo.cpp, lvmutils.cpp and lvmexecute.cpp: the interrupt is also called (with
gc = -2) after C calls a C function, and before two long texts are compared, where a script had no stop.
Not here: Analysis (the type checker), CodeGen (machine code), the command line tools, the tests.
