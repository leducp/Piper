# Inputs:
#   OUTPUT: path to write the generated .cc
#   SOURCE: path to the text file
#   NAME:   function returning the text, declared in piper/app/<NAME>.h

file(READ "${SOURCE}" body)
set(content "// Auto-generated -- do not edit. See app/cmake/embed_text.cmake.\n")
string(APPEND content "#include \"piper/app/${NAME}.h\"\n\n")
string(APPEND content "namespace piper::studio\n{\n")
string(APPEND content "    char const* ${NAME}()\n    {\n")
string(APPEND content "        static char const text[] = R\"PIPER_TEXT(${body})PIPER_TEXT\";\n")
string(APPEND content "        return text;\n")
string(APPEND content "    }\n")
string(APPEND content "}\n")
file(WRITE "${OUTPUT}" "${content}")
