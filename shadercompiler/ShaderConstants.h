// Copyright © 2026 CCP ehf.

#pragma once

#include <vector>

class ASTNode;
class ParserState;
struct Type;

// Constant buffer contents taken from the syntax tree. Nothing here depends on the target API or on the
// compiler that compiles the generated code; the constant buffer layout is left to the caller.

// Returns the declarations of the constants in a struct that the current stage uses (see MarkUsedSymbols),
// in declaration order.
std::vector<ASTNode*> GetUsedMemberDeclarations( ASTNode* structNode );

// Writes the value of a constant's initializer to outDefaultValues, laid out as in the constant buffer, with
// array elements elementStride bytes apart. Supports float and int scalars, vectors and one-dimensional
// arrays; reports an error for other types.
bool WriteConstantInitializer( ParserState& state, ASTNode* initializer, const Type& type, uint8_t* outDefaultValues, size_t elementStride );
