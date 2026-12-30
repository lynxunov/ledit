interactive_tests = [
  # executable name, sources
  ['test-headerbar', 'test-headerbar.c'],
  ['test-traditional-ui', 'test-traditional-ui.c'],
  ['test-tree-view-scrolled-window-sizing', 'test-tree-view-scrolled-window-sizing.c'],
]

foreach test : interactive_tests
  executable(
    test[0], test[1],
    dependencies: AMTK_STATIC_DEP
  )
endforeach
