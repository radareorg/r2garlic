# r2garlic XPS integration for radare2.
# Included from libr/xps/meson.build when r2garlic sources live under
# libr/xps/p/r2garlic/. Appends sources and include paths to the r_core
# aggregate so the static plugin is linked into libr_core.

core_plugins += ['r2garlic']

add_project_arguments(
  [
    '-D_GNU_SOURCE',
    '-DGARLIC_NO_MAIN',
  ],
  language: 'c',
)

add_project_arguments(
  cc.get_supported_arguments([
    '-Wno-unused-variable',
    '-Wno-unused-function',
    '-Wno-unused-parameter',
    '-Wno-unused-but-set-variable',
    '-Wno-implicit-function-declaration',
    '-Wno-incompatible-pointer-types',
    '-Wno-misleading-indentation',
    '-Wno-format',
    '-Wno-sign-compare',
    '-Wno-cast-function-type-mismatch',
  ]),
  language: 'c',
)

garlic_fs = import('fs')
garlic_wrap = garlic_fs.read('../subprojects/garlic.wrap')
foreach line : garlic_wrap.split('\n')
  if line.startswith('directory = ')
    garlic_dir = '../subprojects' / line.split(' = ')[1]
  endif
endforeach
if not garlic_fs.is_file(garlic_dir / 'meson.build')
  error('Run make garlic-source in the r2garlic checkout before configuring XPS')
endif

garlic_sources = garlic_fs.read('../subprojects/packagefiles/garlic/sources.txt').strip().split('\n')
garlic_includes = ['../src', garlic_dir / 'src']
r_core_additional_sources += files('../src/r2garlic.c', '../src/memstream.c')
foreach source : garlic_sources
  path = garlic_dir / source
  directory = garlic_fs.parent(path)
  if not garlic_includes.contains(directory)
    garlic_includes += [directory]
  endif
  r_core_additional_sources += files(path)
endforeach
r_core_additional_inc += include_directories(garlic_includes)
