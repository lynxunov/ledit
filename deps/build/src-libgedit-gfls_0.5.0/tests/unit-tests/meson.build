unit_tests = [
  'test-attribute-keys',
  'test-byte-array',
  'test-encoding',
  'test-encoding-conversion',
  'test-encoding-converter',
  'test-iconv',
  'test-input-stream',
  'test-unsaved-document-titles',
  'test-utf8',
  'test-utils',
  'test-validated-string',
]

foreach test_name : unit_tests
  test_exe = executable(
    test_name,
    test_name + '.c',
    dependencies: GFLS_LIB_DEP
  )
  test(test_name, test_exe)
endforeach
