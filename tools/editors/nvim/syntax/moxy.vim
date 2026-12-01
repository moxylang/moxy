" Vim syntax file for Moxy (.mxy): C plus Moxy keywords and string interpolation.
if exists("b:current_syntax")
  finish
endif

syn case match

syn keyword moxyKeyword if else for while do return match switch case default break continue goto defer await in using
syn keyword moxyStorage static const extern volatile register inline restrict weak unowned strong ref dyn signed unsigned typedef
syn keyword moxyStructure struct enum union interface namespace impl
syn keyword moxyType void bool char short int long float double string auto size_t ssize_t
syn keyword moxyType Result Future map fn
syn match   moxyType "\<u\?int\%(8\|16\|32\|64\)_t\>"
syn keyword moxyOperatorWord sizeof
syn keyword moxyConstant true false null NULL
syn keyword moxyConstructor Ok Err
syn keyword moxySelf self
syn keyword moxyBuiltin print assert eprintln readln panic todo unreachable

syn match moxyAnnotation "@\h\w*"
" test "name" { ... }: a keyword only at file scope before a string
syn match moxyKeyword "^test\ze\s\+\""
" actor Name { ... }, parallel for, spawn { ... }: keywords only there
syn match moxyStructure "^\s*\zsactor\ze\s\+\h\w*\s*{"
syn match moxyKeyword "\<parallel\ze\s\+for\>"
syn match moxyKeyword "\<spawn\ze\s*{"

syn match moxyTypeName "\%(\<\%(struct\|enum\|union\|interface\|namespace\|impl\)\s\+\)\@<=\h\w*"
syn match moxyTypeName "\%(^\s*actor\s\+\)\@<=\h\w*\ze\s*{"
syn match moxyScope "\<\h\w*\ze::"
syn match moxyScopedName "\%(::\)\@<=\h\w*"
syn match moxyFunction "\<\h\w*\ze\s*("
syn match moxyMember "\%(\.\|->\)\@<=\h\w*"

syn match moxyOperator "=>\|->\||>\|\.\.=\?\|??\|?\."

" numbers
syn match moxyNumber "\<\d[0-9_]*\%([uUlL]\{0,3}\)\>"
syn match moxyNumber "\<0[xX][0-9A-Fa-f_]\+\%([uUlL]\{0,3}\)\>"
syn match moxyNumber "\<0[bB][01_]\+\>"
syn match moxyFloat  "\<\d[0-9_]*\.\d[0-9_]*\%([eE][+-]\?\d\+\)\?[fFlL]\?\>"
syn match moxyFloat  "\<\d[0-9_]*[eE][+-]\?\d\+[fFlL]\?\>"

" strings, with \( ... \) interpolation holding nested code
syn match  moxyEscape contained "\\\%([abfnrtv\\'"?0]\|x\x\{1,2}\|\o\{1,3}\|u\x\{4}\|U\x\{8}\)"
syn match  moxyFormat contained "%[-+ #0]*\d*\%(\.\d\+\)\?\%(hh\|h\|ll\|l\|z\|j\|t\|L\)\?[diouxXeEfFgGaAcspn%]"
syn region moxyInterp contained matchgroup=moxyInterpDelim start="\\(" end=")" contains=@moxyCode,moxyParens
syn region moxyParens contained transparent start="(" end=")" contains=@moxyCode,moxyParens
syn region moxyString start=+"+ skip=+\\\\\|\\"+ end=+"\|$+ contains=moxyEscape,moxyFormat,moxyInterp,@Spell
syn match  moxyChar "'\%([^'\\]\|\\.\|\\x\x\{1,2}\|\\\o\{1,3}\)'"

" comments and preprocessor
syn keyword moxyTodo contained TODO FIXME XXX NOTE
syn region moxyComment start="/\*" end="\*/" contains=moxyTodo,@Spell
syn match  moxyComment "//.*$" contains=moxyTodo,@Spell
syn match  moxyInclude "^\s*#\s*include\>\s*\%(<[^>]*>\|\"[^\"]*\"\)" contains=moxyIncludeFile
syn match  moxyIncludeFile contained "<[^>]*>\|\"[^\"]*\""
syn match  moxyDefine "^\s*#\s*define\>.*$" contains=moxyDefineName,moxyString,moxyNumber
syn match  moxyDefineName contained "\%(define\s\+\)\@<=\h\w*"
syn match  moxyPreproc "^\s*#\s*\%(undef\|if\|ifdef\|ifndef\|else\|elif\|endif\|pragma\|error\|warning\|line\)\>.*$"

syn cluster moxyCode contains=moxyKeyword,moxyStorage,moxyStructure,moxyType,moxyOperatorWord,moxyConstant,moxyConstructor,moxySelf,moxyBuiltin,moxyFunction,moxyMember,moxyScope,moxyScopedName,moxyOperator,moxyNumber,moxyFloat,moxyString,moxyChar

hi def link moxyKeyword Statement
hi def link moxyStorage StorageClass
hi def link moxyStructure Structure
hi def link moxyType Type
hi def link moxyTypeName Typedef
hi def link moxyOperatorWord Operator
hi def link moxyOperator Operator
hi def link moxyConstant Constant
hi def link moxyConstructor Function
hi def link moxySelf Identifier
hi def link moxyBuiltin Function
hi def link moxyAnnotation PreProc
hi def link moxyScope Type
hi def link moxyScopedName Function
hi def link moxyFunction Function
hi def link moxyMember Identifier
hi def link moxyNumber Number
hi def link moxyFloat Float
hi def link moxyString String
hi def link moxyChar Character
hi def link moxyEscape SpecialChar
hi def link moxyFormat SpecialChar
hi def link moxyInterpDelim Special
hi def link moxyComment Comment
hi def link moxyTodo Todo
hi def link moxyInclude Include
hi def link moxyIncludeFile String
hi def link moxyDefine Macro
hi def link moxyDefineName Macro
hi def link moxyPreproc PreProc

let b:current_syntax = "moxy"
