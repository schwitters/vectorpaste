# Converts a file into a C++ header with a byte array.
# usage: cmake -DIN=file -DOUT=header.h -DNAME=kSymbol -P embed.cmake
# The header defines `NAME` (unsigned char array, NUL-terminated) and
# `NAMESize` (byte count without the terminator).
file(READ "${IN}" content HEX)
string(LENGTH "${content}" hex_length)
math(EXPR byte_count "${hex_length} / 2")
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${content}")
string(REGEX REPLACE "((0x..,){16})" "\\1\n" bytes "${bytes}")
file(WRITE "${OUT}"
"// Generated from ${IN}. Do not edit.
#pragma once
#include <cstddef>
inline constexpr unsigned char ${NAME}[] = {
${bytes}0x00
};
inline constexpr std::size_t ${NAME}Size = ${byte_count};
")
