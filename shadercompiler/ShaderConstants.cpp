// Copyright © 2026 CCP ehf.

#include "stdafx.h"
#include "ShaderConstants.h"
#include "ASTNode.h"
#include "FXAnalyzer.h"
#include "HLSLParser.h"
#include "ParserState.h"
#include "SymbolTable.h"
#include "Type.h"


std::vector<ASTNode*> GetUsedMemberDeclarations( ASTNode* structNode )
{
	assert( structNode->GetNodeType() == NT_STRUCT );

	std::vector<ASTNode*> result;
	for( auto memberNode : structNode->GetChildren() )
	{
		assert( memberNode && memberNode->GetNodeType() == NT_STRUCT_MEMBER );

		for( auto childNode : memberNode->GetChildren() )
		{
			assert( childNode && childNode->GetNodeType() == NT_NAME_DECLARATION );

			Symbol* symbol = childNode->GetSymbol();
			assert( symbol );

			if( !symbol->used )
			{
				continue;
			}

			result.push_back( childNode );
		}
	}
	return result;
}

static bool WriteInitializerValue( ParserState& state, ASTNode* node, void* outDefaultValues, const Type& type )
{
	Type expectedType = type;
	ExpressionValue value;

	if( type.IsMatrix() )
	{
		state.ShowMessage( node->GetLocation(), EC_UNSUPPORTED_TYPE, type.ToString().c_str() );
		return false;
	}

	if( EvaluateInitializer( state, node, expectedType, value, nullptr ) )
	{
		uint32_t count = type.width * type.height;
		assert( count == value.size() );

		if( type.builtInType == OP_FLOAT )
		{
			float* floatValues = (float*)outDefaultValues;
			for( size_t i = 0; i < count; ++i )
			{
				*floatValues++ = float( value[i].floatValue );
			}
		}
		else if( type.builtInType == OP_INT )
		{
			int32_t* intValues = (int32_t*)outDefaultValues;
			for( size_t i = 0; i < count; ++i )
			{
				*intValues++ = int32_t( value[i].intValue );
			}
		}
		else
		{
			// Type not supported.
			state.ShowMessage( node->GetLocation(), EC_UNSUPPORTED_TYPE, type.ToString().c_str() );
			return false;
		}

		return true;
	}

	return false;
}

bool WriteConstantInitializer( ParserState& state, ASTNode* initializer, const Type& type, uint8_t* outDefaultValues, size_t elementStride )
{
	if( type.arrayDimensions == 0 )
	{
		return WriteInitializerValue( state, initializer, outDefaultValues, type );
	}
	if( type.arrayDimensions == 1 )
	{
		// One initializer per element: the default values only have room for the array's elements.
		size_t elementCount = size_t( type.arraySizes[0] );
		if( initializer->GetChildrenCount() != elementCount )
		{
			state.ShowMessage( initializer->GetLocation(), EC_CUSTOM_ERROR, "array initializer has %zu elements, but the array has %zu", initializer->GetChildrenCount(), elementCount );
			return false;
		}
		for( size_t i = 0; i < elementCount; ++i )
		{
			if( !WriteInitializerValue( state, initializer->GetChild( i ), outDefaultValues + i * elementStride, type ) )
			{
				return false;
			}
		}
		return true;
	}
	state.ShowMessage( initializer->GetLocation(), EC_UNSUPPORTED_TYPE, type.ToString().c_str() );
	return false;
}
