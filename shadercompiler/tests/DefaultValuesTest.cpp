// Copyright © 2026 CCP ehf.

#include "gtest/gtest.h"
#include "EffectCompilerDX11.h"
#include "EffectCompilerDX12.h"
#include "EffectCompilerMetal.h"
#include "EffectData.h"
#include "TesingUtils.h"

#include <algorithm>
#include <cstring>
#include <string>

extern StringTable g_stringTable;

template <typename T>
class DefaultValues : public testing::Test
{
public:
	using Compiler = T;
};

template <typename T>
class RayTracingDefaultValues : public testing::Test
{
public:
	using Compiler = T;
};

#if _WIN32
using DefaultValuesCompilers = ::testing::Types<EffectCompilerDX11, EffectCompilerDX12, EffectCompilerMetal>;
using RayTracingDefaultValuesCompilers = ::testing::Types<EffectCompilerDX12, EffectCompilerMetal>;
#else
using DefaultValuesCompilers = ::testing::Types<EffectCompilerMetal>;
using RayTracingDefaultValuesCompilers = ::testing::Types<EffectCompilerMetal>;
#endif

TYPED_TEST_SUITE( DefaultValues, DefaultValuesCompilers );
TYPED_TEST_SUITE( RayTracingDefaultValues, RayTracingDefaultValuesCompilers );

template <typename Compiler>
static constexpr bool IsMetal = std::is_same_v<Compiler, EffectCompilerMetal>;

// An effect with one pass, whose pixel shader reads the constants in declarations through expression, a float.
// Constants a shader doesn't read are left out of its stage.
static std::string MakeEffect( const char* declarations, const char* expression )
{
	return FormatString( R"SRC(
%s

float4 vs(): SV_Position
{
	return float4( 0.0, 0.0, 0.0, 1.0 );
}

float4 ps(): SV_Target
{
	return float4( %s, 0.0, 0.0, 1.0 );
}

technique t0
{
	pass p0
	{
		vertexshader = compile vs_3_0 vs();
		pixelshader = compile ps_3_0 ps();
	}
}
)SRC",
						 declarations,
						 expression );
}

// A ray tracing library with one miss shader, which reads the constants in declarations through expression, a
// float. They become the library's local inputs.
static std::string MakeLibrary( const char* declarations, const char* expression )
{
	return FormatString( R"SRC(
struct HitInfo
{
	float visibility;
};

%s

[shader("miss")]
void Miss( inout HitInfo payload )
{
	payload.visibility = %s;
}

technique t0
{
	library p0
	{
		MissShader = compile lib_6_3 Miss();
		payloadsize = 4;
	}
}
)SRC",
						 declarations,
						 expression );
}

// Compiles an effect from MakeEffect and returns its pixel shader stage.
template <typename Compiler>
static StageData CompilePixelShader( const std::string& src )
{
	auto data = Compile<Compiler>( src.c_str() );
	if( data.techniques.empty() || data.techniques[0].passes.empty() || data.techniques[0].passes[0].stages.size() < 2 )
	{
		ADD_FAILURE() << "The effect has no pixel shader";
		return {};
	}
	return data.techniques[0].passes[0].stages[1];
}

// Compiles a library from MakeLibrary and returns its local inputs.
template <typename Compiler>
static StageData CompileLocalInputs( const std::string& src )
{
	auto data = Compile<Compiler>( src.c_str() );
	if( data.techniques.empty() || data.techniques[0].libraries.empty() )
	{
		ADD_FAILURE() << "The effect has no library";
		return {};
	}
	return data.techniques[0].libraries[0].localInputs;
}

// Finds a constant by name. Fails the test if there is none.
static const Constant* FindConstant( const StageData& stage, const char* name )
{
	auto constant = std::find_if( begin( stage.constants ), end( stage.constants ), [name]( auto& x ) { return strcmp( g_stringTable.GetString( x.name ), name ) == 0; } );
	if( constant == end( stage.constants ) )
	{
		ADD_FAILURE() << "Constant " << name << " not found";
		return nullptr;
	}
	return &*constant;
}

// Reads a constant's default value at the constant's offset plus byteOffset. Fails the test if the default values
// end before it.
template <typename T>
static T ReadDefaultValue( const StageData& stage, const char* name, size_t byteOffset = 0 )
{
	const Constant* constant = FindConstant( stage, name );
	if( !constant )
	{
		return T();
	}
	size_t offset = constant->offset + byteOffset;
	if( offset + sizeof( T ) > stage.defaultValues.size() )
	{
		ADD_FAILURE() << "Default values of " << name << " end before byte " << offset + sizeof( T );
		return T();
	}
	T value;
	memcpy( &value, &stage.defaultValues[offset], sizeof( T ) );
	return value;
}

TYPED_TEST( DefaultValues, ScalarAndVectorDefaultValuesAreStored )
{
	if( !g_metalCompilerAvailable && IsMetal<typename TestFixture::Compiler> )
	{
		GTEST_SKIP() << "Skipping test: Metal compiler is not available.";
	}

	auto stage = CompilePixelShader<typename TestFixture::Compiler>( MakeEffect( "float A = 0.5;\nfloat3 B = float3( 1, 2, 3 );\nint C = 7;", "A + B.x + B.y + B.z + C" ) );
	EXPECT_EQ( ReadDefaultValue<float>( stage, "A" ), 0.5f );
	EXPECT_EQ( ReadDefaultValue<float>( stage, "B", 0 ), 1.0f );
	EXPECT_EQ( ReadDefaultValue<float>( stage, "B", 4 ), 2.0f );
	EXPECT_EQ( ReadDefaultValue<float>( stage, "B", 8 ), 3.0f );
	EXPECT_EQ( ReadDefaultValue<int32_t>( stage, "C" ), 7 );
}

// An initializer mixing int and float operands is evaluated in float, whichever side the int is on. Two ints are
// evaluated in int.
TYPED_TEST( DefaultValues, MixedIntAndFloatInitializersAreEvaluatedAsFloat )
{
	if( !g_metalCompilerAvailable && IsMetal<typename TestFixture::Compiler> )
	{
		GTEST_SKIP() << "Skipping test: Metal compiler is not available.";
	}

	const struct
	{
		const char* name;
		const char* initializer;
		float expected;
	} cases[] = {
		{ "IntDivFloat", "1/5000.f", 1.0f / 5000.0f },
		{ "IntMulFloat", "2*3.5", 7.0f },
		{ "IntAddFloat", "1+0.5", 1.5f },
		{ "IntSubFloat", "10-0.25", 9.75f },
		{ "FloatDivInt", "1.f/5000", 1.0f / 5000.0f },
		{ "FloatMulInt", "3.5*2", 7.0f },
		{ "FloatAddInt", "0.5+1", 1.5f },
		{ "FloatSubInt", "10.25-1", 9.25f },
		{ "IntDivInt", "7/2", 3.0f },
	};
	std::string declarations, expression;
	for( auto& c : cases )
	{
		declarations += std::string( "float " ) + c.name + " = " + c.initializer + ";\n";
		expression += expression.empty() ? c.name : std::string( " + " ) + c.name;
	}

	auto stage = CompilePixelShader<typename TestFixture::Compiler>( MakeEffect( declarations.c_str(), expression.c_str() ) );
	for( auto& c : cases )
	{
		EXPECT_FLOAT_EQ( ReadDefaultValue<float>( stage, c.name ), c.expected ) << c.name << " = " << c.initializer;
	}
}

TYPED_TEST( DefaultValues, Float2ArrayDefaultValuesUseElementStride )
{
	if( !g_metalCompilerAvailable && IsMetal<typename TestFixture::Compiler> )
	{
		GTEST_SKIP() << "Skipping test: Metal compiler is not available.";
	}

	auto stage = CompilePixelShader<typename TestFixture::Compiler>( MakeEffect( "float2 D[2] = { float2( 1, 2 ), float2( 3, 4 ) };", "D[0].x + D[0].y + D[1].x + D[1].y" ) );
	// DX starts each array element on a new 16 byte register. Metal packs them.
	const size_t stride = IsMetal<typename TestFixture::Compiler> ? 8 : 16;
	EXPECT_EQ( ReadDefaultValue<float>( stage, "D", 0 ), 1.0f );
	EXPECT_EQ( ReadDefaultValue<float>( stage, "D", 4 ), 2.0f );
	EXPECT_EQ( ReadDefaultValue<float>( stage, "D", stride ), 3.0f );
	EXPECT_EQ( ReadDefaultValue<float>( stage, "D", stride + 4 ), 4.0f );
}

TYPED_TEST( DefaultValues, Float3ArrayDefaultValuesUseElementStride )
{
	if( !g_metalCompilerAvailable && IsMetal<typename TestFixture::Compiler> )
	{
		GTEST_SKIP() << "Skipping test: Metal compiler is not available.";
	}

	auto stage = CompilePixelShader<typename TestFixture::Compiler>( MakeEffect( "float3 E[2] = { float3( 1, 2, 3 ), float3( 4, 5, 6 ) };", "E[0].x + E[0].y + E[0].z + E[1].x + E[1].y + E[1].z" ) );
	// Metal packs a float3 array at 12 bytes per element, not 16.
	const size_t stride = IsMetal<typename TestFixture::Compiler> ? 12 : 16;
	for( size_t e = 0; e < 2; ++e )
	{
		for( size_t c = 0; c < 3; ++c )
		{
			EXPECT_EQ( ReadDefaultValue<float>( stage, "E", e * stride + c * 4 ), float( e * 3 + c + 1 ) ) << "Element " << e << ", component " << c;
		}
	}
}

TYPED_TEST( DefaultValues, ConstantsWithoutInitializersHaveNoDefaultValues )
{
	if( !g_metalCompilerAvailable && IsMetal<typename TestFixture::Compiler> )
	{
		GTEST_SKIP() << "Skipping test: Metal compiler is not available.";
	}

	auto stage = CompilePixelShader<typename TestFixture::Compiler>( MakeEffect( "float A;\nfloat3 B;\nfloat2 D[2];", "A + B.x + D[1].y" ) );
	// Default values are only stored up to the last constant with an initializer.
	EXPECT_EQ( stage.constants.size(), 3u );
	EXPECT_TRUE( stage.defaultValues.empty() );
}

TYPED_TEST( DefaultValues, MatrixInitializerIsAnError )
{
	if( !g_metalCompilerAvailable && IsMetal<typename TestFixture::Compiler> )
	{
		GTEST_SKIP() << "Skipping test: Metal compiler is not available.";
	}

	auto src = MakeEffect( "float4x4 M = float4x4( 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16 );", "mul( float4( 1, 1, 1, 1 ), M ).x" );
	EXPECT_FALSE( Compiles<typename TestFixture::Compiler>( src.c_str() ) );
}

// On DX, FXC and DXC reject this before the shader compiler reads the initializer; on Metal the shader compiler does.
TYPED_TEST( DefaultValues, ArrayInitializerWithTooFewElementsIsAnError )
{
	if( !g_metalCompilerAvailable && IsMetal<typename TestFixture::Compiler> )
	{
		GTEST_SKIP() << "Skipping test: Metal compiler is not available.";
	}

	auto src = MakeEffect( "float2 D[3] = { float2( 1, 2 ), float2( 3, 4 ) };", "D[0].x + D[2].x" );
	EXPECT_FALSE( Compiles<typename TestFixture::Compiler>( src.c_str() ) );
}

// The runtime reads dimension as the components of one element, on every API.
TYPED_TEST( DefaultValues, VectorArrayDimensionIsPerElement )
{
	if( !g_metalCompilerAvailable && IsMetal<typename TestFixture::Compiler> )
	{
		GTEST_SKIP() << "Skipping test: Metal compiler is not available.";
	}

	auto stage = CompilePixelShader<typename TestFixture::Compiler>( MakeEffect( "float S[2];\nfloat2 V2[3];\nfloat3 V3[2];\nfloat4 V4[2];", "S[1] + V2[2].x + V3[1].x + V4[1].x" ) );
	const struct
	{
		const char* name;
		uint8_t dimension;
		uint32_t elements;
	} expected[] = { { "S", 1, 2 }, { "V2", 2, 3 }, { "V3", 3, 2 }, { "V4", 4, 2 } };
	for( auto& e : expected )
	{
		if( const Constant* constant = FindConstant( stage, e.name ) )
		{
			EXPECT_EQ( constant->dimension, e.dimension ) << e.name;
			EXPECT_EQ( constant->elements, e.elements ) << e.name;
		}
	}
}

// The runtime tells matrices from vectors by a dimension of 16 alone. The size of an array covers every element:
// on DX each element takes whole registers, except the last, which isn't padded.
TYPED_TEST( DefaultValues, MatrixDimensionIs16 )
{
	if( !g_metalCompilerAvailable && IsMetal<typename TestFixture::Compiler> )
	{
		GTEST_SKIP() << "Skipping test: Metal compiler is not available.";
	}

	auto stage = CompilePixelShader<typename TestFixture::Compiler>( MakeEffect(
		"float4x4 M4;\nfloat3x3 M3;\nfloat4x4 A4[2];\nfloat3x3 A3[2];",
		"mul( float4( 1, 1, 1, 1 ), M4 ).x + mul( float3( 1, 1, 1 ), M3 ).x + mul( float4( 1, 1, 1, 1 ), A4[1] ).x + mul( float3( 1, 1, 1 ), A3[1] ).x" ) );
	// Elements are 0 for a non-array on DX and 1 on Metal, so they're only checked for arrays.
	const struct
	{
		const char* name;
		uint32_t elements;
		uint32_t size;
	} expected[] = { { "M4", 0, 64 }, { "M3", 0, IsMetal<typename TestFixture::Compiler> ? 48u : 44u }, { "A4", 2, 128 }, { "A3", 2, IsMetal<typename TestFixture::Compiler> ? 96u : 92u } };
	for( auto& e : expected )
	{
		if( const Constant* constant = FindConstant( stage, e.name ) )
		{
			EXPECT_EQ( constant->dimension, 16 ) << e.name;
			if( e.elements > 0 )
			{
				EXPECT_EQ( constant->elements, e.elements ) << e.name;
			}
			EXPECT_EQ( constant->size, e.size ) << e.name;
		}
	}
}

// The runtime copies array elements this far apart. DX starts each element on a new 16 byte register and gives it
// whole registers; Metal packs elements at their own size. Non-arrays store 0.
TYPED_TEST( DefaultValues, ArrayStrideIsStored )
{
	if( !g_metalCompilerAvailable && IsMetal<typename TestFixture::Compiler> )
	{
		GTEST_SKIP() << "Skipping test: Metal compiler is not available.";
	}

	auto stage = CompilePixelShader<typename TestFixture::Compiler>( MakeEffect(
		"float S[3];\nfloat2 V2[3];\nfloat3 V3[2];\nfloat4 V4[2];\nfloat3x3 A3[2];\nfloat4x4 A4[2];\nfloat4 N4;\nfloat4x4 M4;",
		"S[2] + V2[2].x + V3[1].x + V4[1].x + mul( float3( 1, 1, 1 ), A3[1] ).x + mul( float4( 1, 1, 1, 1 ), A4[1] ).x + N4.x + mul( float4( 1, 1, 1, 1 ), M4 ).x" ) );
	const bool metal = IsMetal<typename TestFixture::Compiler>;
	const struct
	{
		const char* name;
		uint32_t stride;
	} expected[] = { { "S", metal ? 4u : 16u }, { "V2", metal ? 8u : 16u }, { "V3", metal ? 12u : 16u }, { "V4", 16 }, { "A3", 48 }, { "A4", 64 }, { "N4", 0 }, { "M4", 0 } };
	for( auto& e : expected )
	{
		if( const Constant* constant = FindConstant( stage, e.name ) )
		{
			EXPECT_EQ( constant->stride, e.stride ) << e.name;
		}
	}
}

TYPED_TEST( RayTracingDefaultValues, ScalarAndVectorDefaultValuesAreStored )
{
	if( !g_metalCompilerAvailable && IsMetal<typename TestFixture::Compiler> )
	{
		GTEST_SKIP() << "Skipping test: Metal compiler is not available.";
	}

	auto stage = CompileLocalInputs<typename TestFixture::Compiler>( MakeLibrary( "float A = 0.5;\nfloat3 B = float3( 1, 2, 3 );\nint C = 7;", "A + B.x + B.y + B.z + C" ) );
	EXPECT_EQ( ReadDefaultValue<float>( stage, "A" ), 0.5f );
	EXPECT_EQ( ReadDefaultValue<float>( stage, "B", 0 ), 1.0f );
	EXPECT_EQ( ReadDefaultValue<float>( stage, "B", 4 ), 2.0f );
	EXPECT_EQ( ReadDefaultValue<float>( stage, "B", 8 ), 3.0f );
	EXPECT_EQ( ReadDefaultValue<int32_t>( stage, "C" ), 7 );
}

TYPED_TEST( RayTracingDefaultValues, Float2ArrayDefaultValuesUseElementStride )
{
	if( !g_metalCompilerAvailable && IsMetal<typename TestFixture::Compiler> )
	{
		GTEST_SKIP() << "Skipping test: Metal compiler is not available.";
	}

	auto stage = CompileLocalInputs<typename TestFixture::Compiler>( MakeLibrary( "float2 D[2] = { float2( 1, 2 ), float2( 3, 4 ) };", "D[0].x + D[0].y + D[1].x + D[1].y" ) );
	// DX starts each array element on a new 16 byte register. Metal packs them.
	const size_t stride = IsMetal<typename TestFixture::Compiler> ? 8 : 16;
	EXPECT_EQ( ReadDefaultValue<float>( stage, "D", 0 ), 1.0f );
	EXPECT_EQ( ReadDefaultValue<float>( stage, "D", 4 ), 2.0f );
	EXPECT_EQ( ReadDefaultValue<float>( stage, "D", stride ), 3.0f );
	EXPECT_EQ( ReadDefaultValue<float>( stage, "D", stride + 4 ), 4.0f );
}

TYPED_TEST( RayTracingDefaultValues, Float3ArrayDefaultValuesUseElementStride )
{
	if( !g_metalCompilerAvailable && IsMetal<typename TestFixture::Compiler> )
	{
		GTEST_SKIP() << "Skipping test: Metal compiler is not available.";
	}

	auto stage = CompileLocalInputs<typename TestFixture::Compiler>( MakeLibrary( "float3 E[2] = { float3( 1, 2, 3 ), float3( 4, 5, 6 ) };", "E[0].x + E[0].y + E[0].z + E[1].x + E[1].y + E[1].z" ) );
	// Metal packs a float3 array at 12 bytes per element, not 16.
	const size_t stride = IsMetal<typename TestFixture::Compiler> ? 12 : 16;
	for( size_t e = 0; e < 2; ++e )
	{
		for( size_t c = 0; c < 3; ++c )
		{
			EXPECT_EQ( ReadDefaultValue<float>( stage, "E", e * stride + c * 4 ), float( e * 3 + c + 1 ) ) << "Element " << e << ", component " << c;
		}
	}
}

TYPED_TEST( RayTracingDefaultValues, ConstantsWithoutInitializersHaveNoDefaultValues )
{
	if( !g_metalCompilerAvailable && IsMetal<typename TestFixture::Compiler> )
	{
		GTEST_SKIP() << "Skipping test: Metal compiler is not available.";
	}

	auto stage = CompileLocalInputs<typename TestFixture::Compiler>( MakeLibrary( "float A;\nfloat3 B;\nfloat2 D[2];", "A + B.x + D[1].y" ) );
	// Default values are only stored up to the last constant with an initializer.
	EXPECT_EQ( stage.constants.size(), 3u );
	EXPECT_TRUE( stage.defaultValues.empty() );
}

TYPED_TEST( RayTracingDefaultValues, ArrayStrideIsStored )
{
	if( !g_metalCompilerAvailable && IsMetal<typename TestFixture::Compiler> )
	{
		GTEST_SKIP() << "Skipping test: Metal compiler is not available.";
	}

	auto stage = CompileLocalInputs<typename TestFixture::Compiler>( MakeLibrary( "float2 D[3];", "D[0].x + D[2].y" ) );
	// DX starts each array element on a new 16 byte register. Metal packs them.
	if( const Constant* constant = FindConstant( stage, "D" ) )
	{
		EXPECT_EQ( constant->stride, IsMetal<typename TestFixture::Compiler> ? 8u : 16u );
	}
}
