project(
    'quickjs-ng',
    'c',
    version: '0.18.0',
    license: 'MIT',
    default_options: [
        'c_std=gnu11',
        'warning_level=0',
        'werror=false',
    ],
)

cc = meson.get_compiler('c')
m_dep = cc.find_library('m', required: false)
dl_dep = cc.find_library('dl', required: false)
threads_dep = dependency('threads')

qjs_c_args = [
    '-D_GNU_SOURCE',
    '-DQUICKJS_NG_BUILD',
    '-funsigned-char',
]

qjs_lib = shared_library(
    'quickjs-ng',
    'dtoa.c',
    'libregexp.c',
    'libunicode.c',
    'quickjs.c',
    c_args: qjs_c_args + ['-DBUILDING_QJS_SHARED'],
    soversion: '0',
    install: false,
    dependencies: [m_dep, dl_dep, threads_dep],
)

quickjs_ng_dep = declare_dependency(
    include_directories: include_directories('.'),
    link_with: qjs_lib,
    dependencies: [m_dep, dl_dep, threads_dep],
)
