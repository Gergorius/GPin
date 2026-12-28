set(GREEDY_HEADER "${CMAKE_SOURCE_DIR}/src/greedy.h")
set(LENGTHS_FILE "${CMAKE_CURRENT_BINARY_DIR}/generated/lengths.h")

set(GREEDY_PAT [=[\(([A-Za-z0-9_]+)]=])

file(READ ${GREEDY_HEADER} content)
string(REGEX MATCHALL ${GREEDY_PAT} names "${content}")
string(REGEX REPLACE ${GREEDY_PAT} "\\1" names "${names}")
list(REMOVE_DUPLICATES names)

file(WRITE ${LENGTHS_FILE} "// auto-generated\n")

foreach(name ${names})
	string(LENGTH ${name} len)
	file(APPEND ${LENGTHS_FILE} "#define LENGTH_${name} ${len}\n")
endforeach()

file(APPEND ${LENGTHS_FILE} "#define LENGTHX(x) x\n")
file(APPEND ${LENGTHS_FILE} "#define LENGTHY(x) LENGTHX(x)\n")
file(APPEND ${LENGTHS_FILE} "#define LENGTH(name) LENGTHY(LENGTH_ ## name)\n")
