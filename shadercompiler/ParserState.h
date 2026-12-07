// Copyright © 2023 CCP ehf.

#pragma once

#include "InlineString.h"
#include "CachingIncludeHandler.h"

class SymbolTable;
class ASTNode;
struct Symbol;

struct FileLocation
{
	unsigned lineNumber;
	InlineString fileName;
};

struct ScannerToken
{
	int type;
	long intValue;
	InlineString stringValue;
	FileLocation fileLocation;

	static ScannerToken ID( const InlineString& value, const FileLocation& location = FileLocation() );
	static ScannerToken FromTokenType( int type, const FileLocation& location = FileLocation() );
};

enum PreprocessorScanResult
{
	PPSR_ERROR,
	PPSR_EOF,
	PPSR_OK,
};

enum PreprocessorTokenType
{
	PPT_ID,
	PPT_INT_CONST,
	PPT_FLOAT_CONST,
	PPT_CHAR_CONST,
	PPT_STRING_CONST,
	PPT_OPERATOR,
	PPT_PP_OPERATOR,
};

struct PreprocessorToken
{
	PreprocessorTokenType type;
	InlineString string;
	FileLocation fileLocation;
};

struct PreprocessorDefine
{
	FileLocation location;
	std::vector<InlineString> parameters;
	InlineString value;
};

enum ErrorCode
{
	// params: %s - token string
	EC_SYNTAX_ERROR,
	// params: none
	EC_UNEXPECTED_EOF,
	// params: %c - character
	EC_UNEXPECTED_CHARACTER,
	// params: %s - identifier name
	EC_UNDECLARED_IDENTIFIER,
	// params: %s - identifier name
	EC_IDENTIFIER_REDEFINITION,
	// params: %s - identifier name
	EC_PARAMETER_REDEFINITION,
	// params: none
	EC_INVALID_PACK_OFFSET,
	// params: none
	EC_INVALID_REGISTER,
	// params: none
	EC_NO_TECHNIQUE,
	// params: %s - annotation name
	EC_ANNOTATION_TYPE_MISMATCH,
	// params: none
	EC_REGISTER_ASSIGNMENT_DEPRECATED,
	// params: %s - function name, %s - extended diagnostics
	EC_NO_OVERRIDE,


	// params: none
	EC_INVALID_INDEXING,
	// params: %s - substript
	EC_INVALID_SUBSCRIPT,
	// params: none
	EC_TYPE_MISMATCH,
	// params: none
	EC_INT_TYPE_REQUIRED,
	// params: none
	EC_SCALAR_VECTOR_TYPE_REQUIRED,
	// params: %s - from type, %s - to type
	EC_INVALID_CAST,

	// FX state evaluation
	// params: %s - state name
	EC_INVALID_STATE,
	// params: %s - state value
	EC_INVALID_STATE_VALUE,
	// params: %s - type name
	EC_UNSUPPORTED_TYPE,
	// params: %s - symbol name
	EC_UNINITIALIZED_VAR,
	// params: none
	EC_STRUCTS_NOT_SUPPORTED,
	// params: none
	EC_INVALID_IMPLICIT_CAST,
	// params: %s - operator name
	EC_OPERATOR_TYPE_MISMATCH,
	// params: %s - operator name
	EC_SIDE_EFFECT_IN_STATE_ASSIGMENT,
	// params: %i - index value
	EC_INDEX_OUT_OF_RANGE,
	// params: %s - swizzle
	EC_INVALID_SWIZZLE,
	// params: %s - function name
	EC_FUNCTIONS_NOT_SUPPORTED,
	// params: none
	EC_OPERATOR_NOT_SUPPORTED,
	// params: none
	EC_INCORRECT_NUMBER_OF_ARGS,

	// params: %s - sampler name, %s - type, %s - type
	EC_MISMATCHED_SAMPLER_TYPE,
	// params: %s - sampler name, %s - type, %s - type
	EC_MISMATCHED_TEXTURE_TYPE,
	// params: %s - sampler name
	EC_SAMPLER_WITHOUT_TEXTURE,

	// params: %s - symbol name
	EC_PREPROCESSOR_UNDEFINED_SYMBOL,
	// params: none
	EC_PREPROCESSOR_MISPLACED_ELIF,
	// params: none
	EC_PREPROCESSOR_MISPLACED_ELSE,
	// params: none
	EC_PREPROCESSOR_MISPLACED_ENDIF,
	// params: %s - path
	EC_FILE_NOT_FOUND,
	// params: none
	EC_EOF_IN_MACRO,
	// params: %s - macro name
	EC_INCORRECT_MACRO_PARAMETER_COUNT,
	// params: none
	EC_INVALID_INCLUDE_PATH,
	// params: none
	EC_UNEXPECTED_EOL,
	// params: %s - user message
	EC_USER_ERROR,
	// params: %s - state name
	EC_STATE_DEPRECATED,
	// params: none
	EC_MULTIPLE_REGISTER_BINDINGS,
	// params: format string, ...
	EC_CUSTOM_ERROR,
	// params: format string, ...
	EC_CUSTOM_WARNING,
};

struct PreprocessorCondition
{
	bool skipMode;
	bool inheridedSkipMode;
	bool used;
	bool seenElse;
};


struct PermutationOption
{
	std::string name;
	int value;
};

struct Permutation
{
	std::string name;
	std::vector<PermutationOption> options;
	std::string defaultOption;
	std::string description;
	unsigned char type;
	FileLocation location;
};

typedef std::vector<Permutation> Permutations;

class ParserState
{
public:
	enum Mode
	{
		HLSL,
		FX,
	};

	ParserState( const InlineString& code );
	~ParserState();

	bool DiscoverPermutations( Permutations& permutations );
	bool Parse();
	PreprocessorScanResult EvaluatePreprocessorCondition( const InlineString& string, bool& result );

	bool HasErrors() const;
	ASTNode* GetTree();
	SymbolTable& GetSymbolTable();

	FileLocation& GetCurrentLocation();

	// Copies of existing names.
	InlineString AllocateName( const char* name );
	InlineString AllocateName( const InlineString& name );

	// Used to generate names that are "global", i.e. the same for all stages in the permutation.
	// These are globally available things, such as textures, cbuffers, entrypoints, etc.
	InlineString AllocateGlobalName();
	InlineString AllocateGlobalName( const char* prefix );

	// Used to generate names that are local to a specific shader stage. The name allocator is reset
	// between each stage. This ensures that the names generated for later shader stages are not
	// affected by allocations in earlier stages. Otherwise, two permutations with identical pixel
	// shaders but different vertex shaders can allocate different names for the pixel shaders,
	// causing a cache miss on otherwise identical shaders.
	void ResetLocalNames();
	InlineString AllocateLocalName();
	InlineString AllocateLocalName( const char* prefix );
	InlineString AllocateLocalName( const InlineString& prefix );

	char* AllocateString( size_t size );

	void ShowMessage( const FileLocation& location, int32_t errorCode, ... );
	void ShowMessage( const ScannerToken& token, int32_t errorCode, ... );
	void ShowMessage( int32_t errorCode, ... );

	void AddOfflineStatement( ASTNode* node );
	void MoveOfflineStatements( ASTNode* to );
	void SetTree( ASTNode* root );

	const char*& GetStreamPosition();
	const char* GetStreamEnd();
	bool InMacro() const;
	bool InSkipMode() const;
	bool InDiscoverMode() const;
	PreprocessorScanResult GetPreprocessorToken( PreprocessorToken& token );

	void IncludeFile( const InlineString& fileName, CachingIncludeHandler::IncludeType includeType );
	void ParseDefine( const PreprocessorDefine& define, const FileLocation& location, const std::vector<InlineString>& arguments );
	PreprocessorDefine* FindDefine( const InlineString& name );

	void AddPragma( const InlineString& string );
	void ResetPragmaUsage();
	bool GetPragma( const FileLocation& location, InlineString& string );

	const std::set<Symbol*>& GetDX9TextureFunctions();
	const std::map<const char*, Symbol*>& GetDX9Functions();

	bool m_newLine;
	Mode m_mode;
	int m_preprocessorConditionResult;
	bool m_expandMacros;

	std::map<InlineString, PreprocessorDefine> m_defines;
	std::vector<PreprocessorCondition> m_prepocessorConditions;

	struct SamplerDefinition
	{
		const Symbol* name;
		ASTNode* definition;
	};
	std::vector<SamplerDefinition> m_bindlessSamplers;

	ASTNode* NewNode( int nodeType );
	ASTNode* NewNode( int nodeType, const ScannerToken& token );

	void AddBindlessSampler( const Symbol* name, ASTNode* definition );

private:
	void ShowMessageImpl( const FileLocation& location, int32_t errorCode, va_list args );
	bool FindConcatOperator( size_t depth );
	bool ParseMacroArguments( std::vector<InlineString>& arguments );
	InlineString JoinTokens( const std::vector<PreprocessorToken>& tokens );
	void AddIntrinsics();

	struct FileContents
	{
		FileLocation location;
		InlineString code;
		const char* position;
		bool isMacro;
		std::map<InlineString, PreprocessorDefine> arguments;
	};
	std::vector<FileContents> m_fileStack;

	struct Pragma
	{
		InlineString pragma;
		FileLocation location;
		bool used;
	};
	std::vector<Pragma> m_pragmas;

	SymbolTable* m_symbols;
	ASTNode* m_root;
	ASTNode* m_offlineStatements;
	bool m_hasErrors;
	bool m_inPreprocessorCondition;
	bool m_inDiscoverMode;

	std::vector<char*> m_strings;
	unsigned m_globalNameCount = 0;
	unsigned m_localNameCount = 0;
	std::set<Symbol*> m_dx9TextureFunctions;
	std::map<const char*, Symbol*> m_dx9Functions;
};
