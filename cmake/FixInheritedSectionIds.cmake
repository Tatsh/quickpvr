# Remove the `?.` suffix from the identifiers of inherited member sections in the HTML in HTML_DIR.
#
# The tag files of learn.microsoft.com and developer.apple.com end every file name in `?.`, which
# prevents Doxygen from appending `.html` to the links. Doxygen also builds the identifier of the
# section of members inherited from such a class from the file name. The script that expands the
# section uses the identifier as a CSS class selector, in which `?` and `.` are not valid. Links
# retain the suffix.
file(GLOB html_files "${HTML_DIR}/*.html")
foreach(html_file IN LISTS html_files)
  file(READ "${html_file}" contents)
  string(FIND "${contents}" "?." position)
  if(position EQUAL -1)
    continue()
  endif()
  string(REGEX REPLACE "([ '])((pub|pro|pac|pri)_[a-z_]+_[A-Za-z0-9_-]+)\\?\\." "\\1\\2" fixed
                       "${contents}")
  if(NOT fixed STREQUAL contents)
    file(WRITE "${html_file}" "${fixed}")
  endif()
endforeach()
