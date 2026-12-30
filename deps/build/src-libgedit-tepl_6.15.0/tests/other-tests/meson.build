other_tests = [
  'test-utils-gsettings',
]

foreach test_name : other_tests
  executable(
    test_name,
    test_name + '.c',
    dependencies: TEPL_STATIC_DEP,
  )
endforeach

# Other tests requiring additional configuration

gsv_lang_dir = dependency('libgedit-gtksourceview-300').get_variable(pkgconfig: 'prefix') / 'share/libgedit-gtksourceview-300/language-specs'
executable(
  'test-code-comment',
  'test-code-comment.c',
  dependencies: TEPL_STATIC_DEP,
  c_args: '-DGSV_LANG_DIR="@0@"'.format(gsv_lang_dir),
)
