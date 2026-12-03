# The same build for Meson: a custom_target runs `moxy emit` on the .mxy file,
# and its output is compiled with the C files. depend_files lists the headers
# the .mxy file includes, so editing one regenerates the C.
project('app', 'c')

moxy = find_program('moxy')

words_c = custom_target('words',
  input: 'src/words.mxy',
  output: 'words.c',
  command: [moxy, 'emit', '@INPUT@', '-o', '@OUTPUT@'],
  depend_files: ['src/text.h'])

executable('app', ['src/main.c', 'src/lower.c', words_c],
  include_directories: include_directories('src'))
