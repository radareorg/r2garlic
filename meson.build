project(
  'r2garlic', 'c',
  version: '0.1.3',
  meson_version: '>=0.63.0',
  license: 'MIT',
  default_options: [
    'c_std=c11',
    'warning_level=2',
    'werror=false',
    'buildtype=debugoptimized',
  ],
)

cc = meson.get_compiler('c')

add_project_arguments(
  [
    '-D_GNU_SOURCE',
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

r2_fallback = find_program('r2', required: false)
if r2_fallback.found()
  r2_cflags = run_command(r2_fallback, '-H', 'R2_CFLAGS', check: true).stdout().strip().split()
  r2_ldflags = run_command(r2_fallback, '-H', 'R2_LDFLAGS', check: true).stdout().strip().split()
  r2_libs = run_command(r2_fallback, '-H', 'R2_LIBS', check: true).stdout().strip().split()
  r2_fallback_dep = declare_dependency(
    compile_args: r2_cflags,
    link_args: r2_ldflags + r2_libs,
  )
else
  r2_ldflags = []
  r2_fallback_dep = declare_dependency()
endif

# Windows release ZIPs are relocatable and are not registered with pkg-config.
# Fall back to the paths reported by r2 when pkg-config cannot find its SDK.
r_core_dep = dependency('r_core', required: false)
if not r_core_dep.found()
  r_core_dep = r2_fallback_dep
endif

# Regenerate the build when the pinned archive or its patch list changes.
fs = import('fs')
fs.read('subprojects/garlic.wrap')
garlic_dep = subproject('garlic').get_variable('garlic_dep')

r2_plugindir = get_option('r2_plugindir')
if r2_plugindir == ''
  r2 = find_program('r2', required: false)
  if r2.found()
    r2_user_plugins = run_command(r2, '-H', 'R2_USER_PLUGINS', check: false)
    if r2_user_plugins.returncode() == 0
      r2_plugindir = r2_user_plugins.stdout().strip()
    endif
  endif
endif

if r2_plugindir == ''
  r2_plugindir = join_paths(get_option('libdir'), 'radare2', 'plugins')
  warning('r2 was not found; installing the plugin under ' + r2_plugindir)
endif

shared_library(
  'core_r2garlic',
  files(
    'src/r2garlic.c',
    'src/memstream.c',
  ),
  link_args: r2_ldflags,
  dependencies: [r_core_dep, garlic_dep],
  name_prefix: '',
  install: true,
  install_dir: r2_plugindir,
)

message('r2garlic plugin install path: ' + r2_plugindir)
