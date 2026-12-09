project('garlic', 'c', license: 'Apache-2.0', default_options: ['c_std=c11'])

cc = meson.get_compiler('c')
fs = import('fs')

add_project_arguments(
  [
    '-D_GNU_SOURCE',
    '-DGARLIC_NO_MAIN',
    '-Wno-sign-compare',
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
    '-Wno-format-security',
    '-Wno-sign-compare',
    '-Wno-cast-function-type-mismatch',
  ]),
  language: 'c',
)

# Keep the source list shared with Make and radare2's XPS build.
sources = fs.read('sources.txt').strip().split('\n')
include_paths = ['src']
foreach source : sources
  directory = fs.parent(source)
  if not include_paths.contains(directory)
    include_paths += [directory]
  endif
endforeach
inc = include_directories(include_paths)

platform_deps = [dependency('threads')]
if host_machine.system() == 'windows'
  platform_deps += [cc.find_library('ws2_32')]
endif

libgarlic = static_library(
  'garlic',
  sources,
  include_directories: inc,
  dependencies: platform_deps,
  pic: true,
)

garlic_dep = declare_dependency(
  include_directories: inc,
  dependencies: platform_deps,
  link_with: libgarlic,
)
