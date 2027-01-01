#ifndef EXECBASICS_H
#define EXECBASICS_H 1

#include "sysdefs.h"
#include "executionerrors.h"
#include "object.h"

enum MCInterfaceExecGoVisibility
{
	kMCInterfaceExecGoVisibilityImplicit,
	kMCInterfaceExecGoVisibilityExplicitVisible,
	kMCInterfaceExecGoVisibilityExplicitInvisible
};

enum MCExecValueType
{
	kMCExecValueTypeNone,

	kMCExecValueTypeValueRef,
	kMCExecValueTypeBooleanRef,
	kMCExecValueTypeStringRef,
	kMCExecValueTypeNameRef,
	kMCExecValueTypeDataRef,
	kMCExecValueTypeArrayRef,
    kMCExecValueTypeNumberRef,

	kMCExecValueTypeUInt,
	kMCExecValueTypeInt,
    kMCExecValueTypeBool,
    kMCExecValueTypeDouble,
    kMCExecValueTypeFloat,
    kMCExecValueTypeChar,
    kMCExecValueTypePoint,
    kMCExecValueTypeColor,
    kMCExecValueTypeRectangle,
};

struct MCExecValue
{
public:
	MCExecValue()
	{
		MCMemoryClear(*this);
		type = kMCExecValueTypeNone;
	}
	union
	{
		MCValueRef valueref_value;
		MCBooleanRef booleanref_value;
		MCStringRef stringref_value;
		MCNameRef nameref_value;
		MCDataRef dataref_value;
		MCArrayRef arrayref_value;
		MCNumberRef numberref_value;

		uinteger_t uint_value;
		integer_t int_value;
		bool bool_value;
		double double_value;
		float float_value;
		char_t char_value;
		MCPoint point_value;
		MCColor color_value;
		MCRectangle rectangle_value;
        intenum_t enum_value;
	};
	MCExecValueType type;
};

struct MCExecEnumTypeElementInfo
{
	const char *tag;
	intenum_t value;
	bool read_only;
};

struct MCExecEnumTypeInfo
{
	const char *name;
	uindex_t count;
	MCExecEnumTypeElementInfo *elements;
};

class MCExecContext
{
public:
    MCExecContext()
    {
        memset(this, 0, sizeof(MCExecContext));
        m_itemdel = MCValueRetain(kMCCommaString);
        m_columndel = MCValueRetain(kMCTabString);
        m_rowdel = MCValueRetain(kMCLineEndString);
        m_linedel = MCValueRetain(kMCLineEndString);
        m_nffw = 8;
        m_nftrailing = 6;
        m_cutoff = 35;
        m_stat = ES_NORMAL;
        m_string_options = kMCStringOptionCompareCaseless;
    }


    MCExecContext(const MCExecContext& p_ctxt)
        : m_stat(ES_NORMAL)
	{
        *this = p_ctxt;
        MCValueRetain(p_ctxt . m_itemdel);
        MCValueRetain(p_ctxt . m_linedel);
        MCValueRetain(p_ctxt . m_rowdel);
        MCValueRetain(p_ctxt . m_columndel);
	}

    MCExecContext(MCObject *object, MCHandlerlist *hlist, MCHandler *handler)
    {
        memset(this, 0, sizeof(MCExecContext));
        m_object . object = object;
        m_object . part_id = 0;
        m_hlist = hlist;
        m_curhandler = handler;
        m_itemdel = MCValueRetain(kMCCommaString);
        m_columndel = MCValueRetain(kMCTabString);
        m_rowdel = MCValueRetain(kMCLineEndString);
        m_linedel = MCValueRetain(kMCLineEndString);
        m_nffw = 8;
        m_nftrailing = 6;
        m_cutoff = 35;
        m_stat = ES_NORMAL;
        m_string_options = kMCStringOptionCompareCaseless;
    }

    ~MCExecContext()
    {
        MCValueRelease(m_itemdel);
        MCValueRelease(m_linedel);
        MCValueRelease(m_rowdel);
        MCValueRelease(m_columndel);
    }

	//////////


	Exec_stat GetExecStat(void)
	{
		return m_stat;
	}

    void SetExecStat(Exec_stat p_stat)
    {
        m_stat = p_stat;
    }

	///////////

	bool HasError(void)
	{
        return (m_stat == ES_ERROR || m_stat == ES_NOT_FOUND || m_stat == ES_NOT_HANDLED);
	}

	void Throw(void)
	{
		m_stat = ES_ERROR;
	}

	void IgnoreLastError()
	{
		m_stat = ES_NORMAL;
	}

    void SetIsReturnHandler()
    {
        m_stat = ES_RETURN_HANDLER;
    }

	Exec_stat Catch(uint16 line, uint16 pos);

	void LegacyThrow(Exec_errors error, MCValueRef hint = nil);
	void LegacyThrow(Exec_errors error, uint32_t hint);
	void UserThrow(MCStringRef string);

	void Unimplemented(void)
	{
		abort();
	}

	//////////

	bool GetCaseSensitive(void) const
	{
        return (m_string_options & kMCStringOptionFoldBit) == 0;
	}

    bool GetFormSensitive(void) const
    {
        return (m_string_options & kMCStringOptionNormalizeBit) == 0;
    }

    MCStringOptions GetStringComparisonType() const
    {
        return m_string_options;
    }

	bool GetConvertOctals(void) const
	{
        return m_convertoctals == True;
	}

	bool GetWholeMatches(void) const
	{
        return m_wholematches == True;
	}

	bool GetUseUnicode(void) const
	{
        return m_useunicode == True;
	}

	bool GetUseSystemDate(void) const
	{
        return m_usesystemdate == True;
	}

    // OXT-Beyond: the handler-local sequencesAsLists: whether an array
    // marked as a sequence ("as a sequence", a List from LCB) goes into
    // LCB as a List, at any depth (MCExtensionTryToConvertFromScriptType)
    bool GetSequencesAsLists(void) const
    {
        return m_sequencesaslists;
    }

	MCStringRef GetLineDelimiter(void) const
	{
        return m_linedel;
	}

	MCStringRef GetItemDelimiter(void) const
	{
        return m_itemdel;
	}

	MCStringRef GetColumnDelimiter(void) const
	{
        return m_columndel;
	}

	MCStringRef GetRowDelimiter(void) const
	{
        return m_rowdel;
	}

	uint16 GetCutOff(void) const
	{
        return m_cutoff;
	}

	uinteger_t GetNumberFormatWidth() const
	{
        return m_nffw;
	}

	uinteger_t GetNumberFormatTrailing() const
	{
        return m_nftrailing;
	}

	uinteger_t GetNumberFormatForce() const
	{
        return m_nfforce;
	}

	//////////

	void SetNumberFormat(uint16 p_fw, uint16 p_trailing, uint16 p_force)
    {
        m_nffw = p_fw;
        m_nftrailing = p_trailing;
        m_nfforce = p_force;
    }

	void SetCaseSensitive(bool p_value)
	{
        if (p_value)
            m_string_options &= ~(unsigned)kMCStringOptionFoldBit;
        else
            m_string_options |= kMCStringOptionFoldBit;
	}

    void SetFormSensitive(bool p_value)
    {
        if (p_value)
            m_string_options &= ~(unsigned)kMCStringOptionNormalizeBit;
        else
            m_string_options |= kMCStringOptionNormalizeBit;
    }

	void SetConvertOctals(bool p_value)
	{
        m_convertoctals = p_value;
	}

	void SetWholeMatches(bool p_value)
	{
        m_wholematches = p_value;
	}

	void SetUseUnicode(bool p_value)
	{
        m_useunicode = p_value;
	}

	void SetUseSystemDate(bool p_value)
	{
        m_usesystemdate = p_value;
	}

    void SetSequencesAsLists(bool p_value)
    {
        m_sequencesaslists = p_value;
    }

	void SetCutOff(uint16 p_value)
	{
        m_cutoff = p_value;
	}

	void SetLineDelimiter(MCStringRef p_value)
	{
        MCValueAssign(m_linedel, p_value);
	}

	void SetItemDelimiter(MCStringRef p_value)
	{
        MCValueAssign(m_itemdel, p_value);
	}

	void SetColumnDelimiter(MCStringRef p_value)
	{
        MCValueAssign(m_columndel, p_value);
	}

	void SetRowDelimiter(MCStringRef p_value)
	{
        MCValueAssign(m_rowdel, p_value);
    }

    //////////

	// Convert the given valueref to a string. If the type is not convertable
	// to a string, the empty string is returned.
	// This method should be used in cases where a string is required and
	// we want to silently convert non-stringables to empty.
	bool ForceToString(MCValueRef value, MCStringRef& r_string);
	bool ForceToBoolean(MCValueRef value, MCBooleanRef& r_boolean);

	// These attempt to convert the value as specified, returning 'true' if successeful.
	// These will raise an appropriate error if the conversion fails and
	// strict mode is on. If strict mode is off (the default) then default
	// values will be returned for things that can't be converted.
	//   (boolean - false, string - empty, number/integer/real - 0, array -
	//    empty array).
	bool ConvertToBoolean(MCValueRef value, MCBooleanRef& r_boolean);
	bool ConvertToString(MCValueRef value, MCStringRef& r_string);
    bool ConvertToData(MCValueRef p_value, MCDataRef& r_data);
    bool ConvertToName(MCValueRef p_value, MCNameRef& r_data);
	bool ConvertToNumber(MCValueRef value, MCNumberRef& r_number);
    // SN-2014-12-03: [[ Bug 14147 ]] Some conversions to an array might not accept a string
	bool ConvertToArray(MCValueRef value, MCArrayRef& r_array, bool p_strict = false);

    bool ConvertToBool(MCValueRef value, bool& r_bool);
	bool ConvertToInteger(MCValueRef value, integer_t& r_integer);
	bool ConvertToUnsignedInteger(MCValueRef value, uinteger_t& r_integer);
	bool ConvertToReal(MCValueRef value, real64_t& r_real);
	bool ConvertToChar(MCValueRef value, char_t& r_real);
	bool ConvertToLegacyPoint(MCValueRef value, MCPoint& r_point);
	bool ConvertToLegacyRectangle(MCValueRef value, MCRectangle& r_rectangle);
	bool ConvertToLegacyColor(MCValueRef value, MCColor& r_color);

    bool ConvertToMutableString(MCValueRef p_value, MCStringRef &r_string);
    bool ConvertToNumberOrArray(MCExecValue &x_value);

	// These attempt to convert the given value as specified. If conversion
	// was successful then 'r_converted' is set to true, else 'false'. If
	// an error occurs (such as out-of-memory), false is returned.
	bool TryToConvertToBoolean(MCValueRef value, bool& r_converted, MCBooleanRef& r_boolean);
	bool TryToConvertToString(MCValueRef value, bool& r_converted, MCStringRef& r_string);
	bool TryToConvertToNumber(MCValueRef value, bool& r_converted, MCNumberRef& r_number);
	bool TryToConvertToInteger(MCValueRef value, bool& r_converted, integer_t& r_integer);
	bool TryToConvertToUnsignedInteger(MCValueRef value, bool& r_converted, uinteger_t& r_integer);
	bool TryToConvertToReal(MCValueRef value, bool& r_converted, real64_t& r_real);
	bool TryToConvertToArray(MCValueRef value, bool& r_converted, MCArrayRef& r_array);
	bool TryToConvertToLegacyPoint(MCValueRef value, bool& r_converted, MCPoint& r_point);
	bool TryToConvertToLegacyRectangle(MCValueRef value, bool& r_converted, MCRectangle& r_rectangle);
	bool TryToConvertToLegacyColor(MCValueRef value, bool& r_converted, MCColor& r_color);

	//////////

	bool CopyElementAsBoolean(MCArrayRef, MCNameRef key, bool case_sensitive, MCBooleanRef &r_boolean);
	bool CopyElementAsString(MCArrayRef, MCNameRef key, bool case_sensitive, MCStringRef &r_string);
	bool CopyElementAsNumber(MCArrayRef, MCNameRef key, bool case_sensitive, MCNumberRef &r_number);
	bool CopyElementAsInteger(MCArrayRef, MCNameRef key, bool case_sensitive, integer_t &r_integer);
	bool CopyElementAsUnsignedInteger(MCArrayRef, MCNameRef key, bool case_sensitive, uinteger_t &r_integer);
	bool CopyElementAsReal(MCArrayRef, MCNameRef key, bool case_sensitive, real64_t &r_real);
	bool CopyElementAsArray(MCArrayRef, MCNameRef key, bool case_sensitive, MCArrayRef &r_array);

	bool CopyElementAsStringArray(MCArrayRef, MCNameRef key, bool case_sensitive, MCArrayRef &r_string_array);
	bool CopyElementAsFilepath(MCArrayRef, MCNameRef key, bool case_sensitive, MCStringRef &r_path);
	bool CopyElementAsFilepathArray(MCArrayRef, MCNameRef key, bool case_sensitive, MCArrayRef &r_path_array);

	bool CopyElementAsEnum(MCArrayRef, MCNameRef key, bool case_sensitive, MCExecEnumTypeInfo *enum_type_info, intenum_t &r_intenum);

	//////////

	bool CopyOptElementAsBoolean(MCArrayRef, MCNameRef key, bool case_sensitive, MCBooleanRef &r_boolean);
	bool CopyOptElementAsString(MCArrayRef, MCNameRef key, bool case_sensitive, MCStringRef &r_string);
	bool CopyOptElementAsStringArray(MCArrayRef, MCNameRef key, bool case_sensitive, MCArrayRef &r_string_array);
	bool CopyOptElementAsFilepath(MCArrayRef, MCNameRef key, bool case_sensitive, MCStringRef &r_path);
	bool CopyOptElementAsFilepathArray(MCArrayRef, MCNameRef key, bool case_sensitive, MCArrayRef &r_path_array);
	bool CopyOptElementAsArray(MCArrayRef p_array, MCNameRef p_key, bool p_case_sensitive, MCArrayRef &r_array);

	//////////

	bool FormatBool(bool p_bool, MCStringRef& r_output);
	bool FormatReal(real64_t p_real, MCStringRef& r_output);
	bool FormatUnsignedInteger(uinteger_t p_integer, MCStringRef& r_output);
	bool FormatInteger(integer_t p_integer, MCStringRef& r_output);
	bool FormatLegacyPoint(MCPoint value, MCStringRef& r_value);
	bool FormatLegacyRectangle(MCRectangle value, MCStringRef& r_value);
	bool FormatLegacyColor(MCColor value, MCStringRef& r_value);


	//////////

	// This method evaluates the given expression returning the result in 'result'.
	// If an error is raised during the course of evaluation, 'false' is returned.
	// Note: This method throws any errors that occur.
	bool EvaluateExpression(MCExpression *expr, Exec_errors p_error, MCExecValue& r_result);

    // These methods try to evaluate / set, as many times as the debug context dictates,
    // only throwing an error if they ultimately fail.
    bool TryToEvaluateExpression(MCExpression *p_expr, uint16 line, uint16 pos, Exec_errors p_error, MCValueRef& r_result);
    bool TryToEvaluateExpressionAsDouble(MCExpression *p_expr, uint16 line, uint16 pos, Exec_errors p_error, double& r_result);
    bool TryToEvaluateParameter(MCParameter *p_param, uint16 line, uint16 pos, Exec_errors p_error, MCExecValue& r_result);
    bool TryToEvaluateExpressionAsNonStrictBool(MCExpression * p_expr, uint16 line, uint16 pos, Exec_errors p_error, bool& r_result);
    bool TryToSetVariable(MCVarref *p_var, uint16 line, uint16 pos, Exec_errors p_error, MCExecValue p_value);

	//////////

	// Note: This method throws any errors that occur.
	bool EnsurePrintingIsAllowed(void);
	bool EnsureDiskAccessIsAllowed(void);
	bool EnsureProcessIsAllowed(void);
	bool EnsureNetworkAccessIsAllowed(void);
	bool EnsurePrivacyIsAllowed(void);

	//////////

    MCVarref *GetIt() const;
	void SetItToEmpty(void);
	void SetItToValue(MCValueRef p_value);

    // Assign the given ExecValue to it, the 'it' variable takes ownership.
	void GiveValueToIt(/* take */ MCExecValue& p_value);

	//////////

    // MW-2011-06-22: [[ SERVER ]] Provides augmented functionality for finding
    //   variables if there is no handler (i.e. global server scope).
    Parse_stat FindVar(MCNameRef p_name, MCVarref** r_var);

    //////////

    MCHandler *GetHandler(void) const
    {
        return m_curhandler;
    }

	void SetHandler(MCHandler *p_handler)
	{
        m_curhandler = p_handler;
	}

    MCHandlerlist *GetHandlerList() const
	{
        return m_hlist;
	}

	void SetHandlerList(MCHandlerlist *p_list)
	{
        m_hlist = p_list;
	}

    MCObject *GetObject(void) const
	{
        return m_object . object;
	}

	// OXT-Beyond: whether the object whose script runs is in a stack whose
	//   hyperTalkCompatible is true
	bool IsHyperTalkCompatible(void) const;

    MCObjectPtr GetObjectPtr(void) const
    {
        return m_object;
    }

    void SetObject(MCObject *p_object)
    {
        m_object . object = p_object;
        m_object . part_id = 0;
    }

	void SetObjectPtr(MCObjectPtr p_object)
	{
        m_object = p_object;
    }

    uint16 GetLine() const
    {
        return m_line;
    }

    void SetLine(uint16 p_line)
    {
        m_line = p_line;
    }

    uint16 GetPos() const
    {
        return m_pos;
    }

    void SetPos(uint16 p_pos)
    {
        m_pos = p_pos;
    }

    void SetLineAndPos(uint16 p_line, uint16 p_pos)
    {
        m_line = p_line;
        m_pos = p_pos;
    }

	void SetParentScript(MCParentScriptUse *p_parentscript)
	{
        m_parentscript = p_parentscript;
	}

    MCParentScriptUse *GetParentScript(void) const
	{
        return m_parentscript;
	}

    // MM-2011-02-16: Added ability to get handle of current object
    MCObjectHandle GetObjectHandle(void) const;
	void SetTheResultToEmpty(void);
	void SetTheResultToValue(MCValueRef p_value);
	void SetTheResultToStaticCString(const char *p_cstring);
    void SetTheResultToNumber(real64_t p_value);
    void GiveCStringToResult(char *p_cstring);
    void SetTheResultToCString(const char *p_string);
    void SetTheResultToBool(bool p_bool);

    void SetTheReturnValue(MCValueRef p_value);
    void SetTheReturnError(MCValueRef p_value);

    // SN-2015-06-03: [[ Bug 11277 ]] Refactor MCExecPoint update
    void deletestatements(MCStatement* p_statements);
    // OXT-Beyond: p_text is true for text that is worked out only if it
    //   compiles, and is left as text otherwise (a merge template's [[...]]
    //   and <?...?>, a parameter of send given as text): a "[" or "{" there
    //   begins no literal array, so that such text is left as it was
    void eval_ctxt(MCExecContext &ctxt, MCStringRef p_expression, MCExecValue &r_value, bool p_text = false);
    void eval(MCExecContext &ctxt, MCStringRef p_expression, MCValueRef &r_value, bool p_text = false);
    void doscript(MCExecContext &ctxt, MCStringRef p_script, uinteger_t p_line, uinteger_t p_pos, bool p_text = false);

	//////////

	bool EvalExprAsValueRef(MCExpression *expr, Exec_errors error, MCValueRef& r_value);
	bool EvalOptionalExprAsValueRef(MCExpression *expr, MCValueRef default_value, Exec_errors error, MCValueRef& r_value);

    bool EvalExprAsBooleanRef(MCExpression *expr, Exec_errors error, MCBooleanRef& r_value);
	bool EvalOptionalExprAsBooleanRef(MCExpression *expr, MCBooleanRef default_value, Exec_errors error, MCBooleanRef& r_value);

    bool EvalExprAsStringRef(MCExpression *expr, Exec_errors error, MCStringRef& r_value);
    bool EvalOptionalExprAsStringRef(MCExpression *expr, MCStringRef default_value, Exec_errors error, MCStringRef& r_value);
    bool EvalOptionalExprAsNullableStringRef(MCExpression *p_expr, Exec_errors p_error, MCStringRef& r_value);
    bool EvalExprAsMutableStringRef(MCExpression *p_expr, Exec_errors p_error, MCStringRef& r_mutable_string);

    bool EvalExprAsNameRef(MCExpression *expr, Exec_errors error, MCNameRef& r_value);
	bool EvalOptionalExprAsNameRef(MCExpression *expr, MCNameRef default_value, Exec_errors error, MCNameRef& r_value);
    bool EvalOptionalExprAsNullableNameRef(MCExpression *p_expr, Exec_errors p_error, MCNameRef& r_value);

    bool EvalExprAsDataRef(MCExpression *expr, Exec_errors error, MCDataRef& r_value);
	bool EvalOptionalExprAsDataRef(MCExpression *expr, MCDataRef default_value, Exec_errors error, MCDataRef& r_value);
    bool EvalOptionalExprAsNullableDataRef(MCExpression *p_expr, Exec_errors p_error, MCDataRef& r_value);

    bool EvalExprAsArrayRef(MCExpression *expr, Exec_errors error, MCArrayRef& r_value);
	bool EvalOptionalExprAsArrayRef(MCExpression *expr, MCArrayRef default_value, Exec_errors error, MCArrayRef& r_value);
    bool EvalOptionalExprAsNullableArrayRef(MCExpression *p_expr, Exec_errors p_error, MCArrayRef& r_value);

    bool EvalExprAsNumberRef(MCExpression *expr, Exec_errors error, MCNumberRef& r_value);
	bool EvalOptionalExprAsNumberRef(MCExpression *expr, MCNumberRef default_value, Exec_errors error, MCNumberRef& r_value);

	bool EvalExprAsUInt(MCExpression *expr, Exec_errors error, uinteger_t& r_uint);
	bool EvalOptionalExprAsUInt(MCExpression *expr, uinteger_t default_value, Exec_errors error, uinteger_t& r_uint);

    bool EvalExprAsInt(MCExpression *expr, Exec_errors error, integer_t& r_int);
	bool EvalOptionalExprAsInt(MCExpression *expr, integer_t default_value, Exec_errors error, integer_t& r_int);

    bool EvalExprAsBool(MCExpression *expr, Exec_errors error, bool& r_bool);
	bool EvalOptionalExprAsBool(MCExpression *expr, bool default_value, Exec_errors error, bool& r_bool);

    bool EvalExprAsNonStrictBool(MCExpression *expr, Exec_errors error, bool& r_bool);

    bool EvalExprAsDouble(MCExpression *expr, Exec_errors error, double& r_double);
	bool EvalOptionalExprAsDouble(MCExpression *expr, double default_value, Exec_errors error, double& r_double);

    bool EvalExprAsChar(MCExpression *expr, Exec_errors error, char_t& r_char);
	bool EvalOptionalExprAsChar(MCExpression *expr, char_t default_value, Exec_errors error, char_t& r_char);

    bool EvalExprAsPoint(MCExpression *expr, Exec_errors error, MCPoint& r_point);
    bool EvalOptionalExprAsPoint(MCExpression *expr, MCPoint *default_value, Exec_errors error, MCPoint *&r_point);

    bool EvalExprAsColor(MCExpression *expr, Exec_errors error, MCColor& r_color);
    bool EvalOptionalExprAsColor(MCExpression *expr, MCColor* default_value, Exec_errors error, MCColor*& r_color);

	bool EvalExprAsRectangle(MCExpression *expr, Exec_errors error, MCRectangle& r_rectangle);
    bool EvalOptionalExprAsRectangle(MCExpression *expr, MCRectangle *default_value, Exec_errors error, MCRectangle *&r_rectangle);

	void TryToEvalExprAsArrayRef(MCExpression *p_expr, Exec_errors p_error, MCArrayRef& r_value);
    void TryToEvalOptionalExprAsColor(MCExpression *p_expr, MCColor *p_default, Exec_errors p_error, MCColor *&r_value);

    bool EvalExprAsStrictUInt(MCExpression *p_expr, Exec_errors p_error, uinteger_t& r_value);

    bool EvalExprAsStrictInt(MCExpression *p_expr, Exec_errors p_error, integer_t& r_value);

private:
	Exec_stat m_stat;

    MCObjectPtr m_object;

    // MW-2009-01-30: [[ Inherited parentScripts ]]
    // We store a reference to the parentScript use which is the current context
    // so we can retrieve the correct script locals. If this is NULL, then we
    // are not in parentScript context.
    MCParentScriptUse *m_parentscript;

    MCHandlerlist *m_hlist;
    MCHandler *m_curhandler;

    MCStringRef m_itemdel;
    MCStringRef m_columndel;
    MCStringRef m_linedel;
    MCStringRef m_rowdel;

    uint16 m_nffw;
    uint16 m_nftrailing;
    uint16 m_nfforce;
    uint16 m_cutoff;
    uint16 m_line;
    uint16 m_pos;

    MCStringOptions m_string_options;

    bool m_convertoctals : 1;
    bool m_wholematches : 1;
    bool m_usesystemdate : 1;
    bool m_useunicode : 1;
    // OXT-Beyond: false, as every handler starts (the constructors clear
    // the context)
    bool m_sequencesaslists : 1;
};

// PoC: current mouse-click position for `the clickLoc`, set by
// Director dispatch (hcSetClickLoc in hc_exec.cpp).
void MCSetClickLoc(int32 p_x, int32 p_y);

// PoC: id of the card currently being dispatched to, for
// `the short id of this card` (chunk.cpp getsetprop shim). Set by
// Director dispatch (hcSetCurrentCardId in hc_exec.cpp) and on
// mid-handler `go`. 0 = no card recorded.
void MCSetCurrentCardId(int32 p_id);
int32 MCGetCurrentCardId(void);

void MCExecTypeRelease(MCExecValue &self);
void MCExecTypeCopy(const MCExecValue &self, MCExecValue &r_dest);
bool MCExecTypeIsValueRef(MCExecValueType p_type);
void MCExecTypeSetValueRef(MCExecValue &self, MCValueRef p_value);
void MCExecTypeConvertToValueRefAndReleaseAlways(MCExecContext& ctxt, MCExecValueType p_from_type, void *p_from_value, MCValueRef& r_value);
void MCExecTypeConvertAndReleaseAlways(MCExecContext& ctxt, MCExecValueType from_type, void *from_value, MCExecValueType to_type, void *to_value);
bool MCExecTypeIsNumber(MCExecValueType p_type);

#endif
