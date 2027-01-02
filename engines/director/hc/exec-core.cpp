/* Proof-of-concept minimal execution core for the HyperCard PoC.
 *
 * This file provides exactly the MCExecContext / MCExecType surface that
 * MCVariable (variable.cpp) needs, so that referencing
 * MCVariable::lookupglobal_cstring from director.cpp links without
 * hc/exec-engine.o (and without pulling scriptpt.o / express.o / newobj.o
 * and their transitive millstone of ~650 undefined symbols).
 *
 * Real implementations are copied verbatim from hc/exec.cpp (ConvertTo*,
 * LegacyThrow, EvalExprAsValueRef, MCExecType*) and hc/express.cpp
 * (MCExpression base) / DONOTUSEhccomplete/handler.cpp
 * (MCHandler::getvar/getcontainer). Anything that would drag in the
 * MCObject object graph (parent scripts, HyperTalk-compatible number
 * formatting, string->number parsing via MCTypeConvertStringToReal,
 * legacy array persistence) is a loud stub: it logs, sets an execution
 * error (or returns IO_ERROR/false), and never fakes success.
 * Replace stubs with the real bodies when their subsystem is imported.
 */

#include "prefix.h"

#include "globdefs.h"
#include "parsedef.h"
#include "filedefs.h"
#include "objdefs.h"
#include "mcio.h"

#include "mcerror.h"
#include "globals-core.h"
#include "util-core.h"
#include "osspec.h"

#include "exec-core.h"
#include "exec.h" // MCExecValueTraits for MCExpression::eval<T>
#include "property.h" // MCProperty stubs below (property.cpp needs the MCObject graph)
#include "funcs.h" // MCFunction stubs below
#include "express.h"
#include "chunk.h" // MCChunk for MCFunction::parsetarget below
#include "hcaction-sink.h" // MCProperty::set bridge below
#include "hcwait-sink.h" // PoC: mouse-button state for `the mouse`/`the mouseclick` below
#include "mcstring.h" // MCN_down/MCN_up for `the mouse` below
#include "handler.h"
#include "parentscript.h"
#include "scriptpt.h"
#include "statemnt.h"
#include "keywords.h"
#include "newobj.h"
#include "variable.h"
#include "securemode.h"
#include "hndlrlst.h"
#include "regex.h" // regexp type for MCR_compile stub

#include "common/debug.h"

#include <cstdlib>

////////////////////////////////////////////////////////////////////////////////
// MCExecContext: the conversions MCVariable actually calls

bool MCExecContext::IsHyperTalkCompatible(void) const
{
	// exec.cpp: a nil object is never HyperTalk-compatible. We have no
	// MCObject graph at all, so this is the true answer, not a stub.
	return false;
}

bool MCExecContext::ConvertToString(MCValueRef p_value, MCStringRef& r_string)
{
	switch (MCValueGetTypeCode(p_value))
	{
	case kMCValueTypeCodeNull:
	case kMCValueTypeCodeArray:
		r_string = MCValueRetain(kMCEmptyString);
		return true;
	case kMCValueTypeCodeBoolean:
		r_string = MCValueRetain(p_value == kMCTrue ? kMCTrueString : kMCFalseString);
		return true;
	case kMCValueTypeCodeName:
		r_string = MCValueRetain(MCNameGetString((MCNameRef)p_value));
		return true;
	case kMCValueTypeCodeString:
		return MCStringCopy((MCStringRef)p_value, r_string);
	case kMCValueTypeCodeData:
		return MCStringCreateWithNativeChars((const char_t *)MCDataGetBytePtr((MCDataRef)p_value), MCDataGetLength((MCDataRef)p_value), r_string);
	case kMCValueTypeCodeList:
		return MCListCopyAsString((MCListRef)p_value, r_string);
	case kMCValueTypeCodeNumber:
	{
		MCNumberRef t_number = reinterpret_cast<MCNumberRef>(p_value);
		if (MCNumberIsInteger(t_number))
			return
				MCStringFormat(r_string, "%d", MCNumberFetchAsInteger(t_number)) &&
				MCStringSetNumericValue(r_string, MCNumberFetchAsReal(t_number));
		else
		{
			// exec.cpp consults IsHyperTalkCompatible() here for INF/NAN
			// spellings; see above - false for us, so plain formatting.
			real64_t t_real = MCNumberFetchAsReal(t_number);
			if (!MCS_isfinite(t_real) && IsHyperTalkCompatible())
			{
				debug("osmo hc stub: MCExecContext::ConvertToString non-finite HyperTalkCompat");
				return false;
			}
			return MCU_r8tos(t_real, m_nffw, m_nftrailing, m_nfforce, r_string);
		}
	}
	default:
		break;
	}
	return false;
}

bool MCExecContext::ConvertToData(MCValueRef p_value, MCDataRef& r_data)
{
	if (MCValueGetTypeCode(p_value) == kMCValueTypeCodeData)
	{
		r_data = MCValueRetain((MCDataRef)p_value);
		return true;
	}

	MCAutoStringRef t_string;
	if (!ConvertToString(p_value, &t_string))
		return false;

	return MCDataConvertStringToData(*t_string, r_data);
}

bool MCExecContext::ConvertToName(MCValueRef p_value, MCNameRef& r_name)
{
	switch (MCValueGetTypeCode(p_value))
	{
	case kMCValueTypeCodeName:
		r_name = MCValueRetain((MCNameRef)p_value);
		return true;
	case kMCValueTypeCodeString:
		return MCNameCreate((MCStringRef)p_value, r_name);
	case kMCValueTypeCodeNumber:
	{
		index_t t_index;
		if (MCNumberStrictFetchAsIndex((MCNumberRef)p_value, t_index))
			return MCNameCreateWithIndex(t_index, r_name);
		break;
	}
	default:
		break;
	}

	MCAutoStringRef t_string;
	if (!ConvertToString(p_value, &t_string))
		return false;

	return MCNameCreate(*t_string, r_name);
}

void MCExecContext::LegacyThrow(Exec_errors p_error, MCValueRef p_hint)
{
	MCeerror->add(p_error, m_line, m_pos, p_hint);
	m_stat = ES_ERROR;
}

void MCExecContext::LegacyThrow(Exec_errors p_error, uint32_t p_hint)
{
	MCeerror->add(p_error, m_line, m_pos, p_hint);
	m_stat = ES_ERROR;
}

// Following upstream exec.cpp's EvalExprAs: evaluate, convert,
// else throw. Empty/None is a valid value (the empty string) --
// operators like `is` legitimately compare against it (`x is
// empty`, `unsetGlobal is true`); refusing it here breaks them.
bool MCExecContext::EvalExprAsValueRef(MCExpression *p_expr, Exec_errors p_error, MCValueRef& r_value)
{
	MCAssert(p_expr != nil);

	MCExecValue t_value;
	p_expr->eval_ctxt(*this, t_value);

	if (t_value.type == kMCExecValueTypeNone)
	{
		MCExecTypeRelease(t_value);
		if (HasError())
		{
			LegacyThrow(p_error);
			return false;
		}
		r_value = MCValueRetain(kMCEmptyString);
		return true;
	}

	if (!HasError())
		MCExecTypeConvertAndReleaseAlways(*this, t_value.type, &t_value, kMCExecValueTypeValueRef, &r_value);

	if (!HasError())
		return true;

	LegacyThrow(p_error);
	return false;
}

////////////////////////////////////////////////////////////////////////////////
// MCValue predicates whose home (foundation-legacy.cpp) is not imported yet.
// Real bodies copied from DONOTUSEhccomplete/foundation-legacy.cpp.

bool MCValueIsEmpty(MCValueRef p_value)
{
	return p_value == kMCNull ||
	        p_value == kMCEmptyName ||
	        (MCValueGetTypeCode(p_value) == kMCValueTypeCodeArray && MCArrayIsEmpty((MCArrayRef)p_value)) ||
	        (MCValueGetTypeCode(p_value) == kMCValueTypeCodeString && MCStringIsEmpty((MCStringRef)p_value)) ||
	        (MCValueGetTypeCode(p_value) == kMCValueTypeCodeName && MCNameIsEmpty((MCNameRef)p_value)) ||
	        (MCValueGetTypeCode(p_value) == kMCValueTypeCodeData && MCDataIsEmpty((MCDataRef)p_value)) ||
	        (MCValueGetTypeCode(p_value) == kMCValueTypeCodeList && MCListIsEmpty((MCListRef)p_value));
}

bool MCValueIsArray(MCValueRef p_value)
{
	return MCValueGetTypeCode(p_value) == kMCValueTypeCodeArray;
}

////////////////////////////////////////////////////////////////////////////////
// Legacy array persistence: only MCVariable::encode/decode use these.
// STUB: import foundation-legacy.cpp properly when stack saving matters.

IO_stat MCArrayLoadFromHandleLegacy(MCArrayRef self, MCSystemFileHandle *p_stream)
{
	debug("osmo hc stub: MCArrayLoadFromHandleLegacy");
	return IO_ERROR;
}

IO_stat MCArraySaveToHandleLegacy(MCArrayRef self, MCSystemFileHandle *p_stream)
{
	debug("osmo hc stub: MCArraySaveToHandleLegacy");
	return IO_ERROR;
}

// MCHandler::getvar/getcontainer and MCParentScriptUse::GetVariable
// are real in handler.o/parentscript.o (added back for stage 2).

////////////////////////////////////////////////////////////////////////////////
// Expression evaluation entry points, copied from exec.cpp.
// eval()/eval_ctxt()/doscript() drive MCScriptPoint + the statement
// factory (MCN_new_statement, newobj.cpp) - this is what pulls the
// parser (scriptpt/express/param/literal/operator/newobj/cmds) back in.

bool MCExecContext::EvaluateExpression(MCExpression *p_expr, Exec_errors p_error, MCExecValue& r_result)
{
	MCAssert(p_expr != nil);

	p_expr->eval_ctxt(*this, r_result);

	if (!HasError())
		return true;

	LegacyThrow(p_error);
	return false;
}

void MCExecContext::deletestatements(MCStatement* p_statements)
{
	while (p_statements != NULL)
	{
		MCStatement *tsptr = p_statements;
		p_statements = p_statements->getnext();
		delete tsptr;
	}
}

static bool MCExecContextParseWholeExpression(MCScriptPoint &sp, MCExpression *&r_exp)
{
	Symbol_type type;
	r_exp = NULL;
	return sp.parseexp(false, true, &r_exp) == PS_NORMAL && sp.next(type) == PS_EOF;
}

static bool MCExecContextParseExpression(MCScriptPoint &sp, MCExpression *&r_exp)
{
	MCNewSyntaxRetry t_retry(sp);
	if (MCExecContextParseWholeExpression(sp, r_exp))
		return true;
	if (!t_retry.Again())
		return false;

	delete r_exp;
	if (MCExecContextParseWholeExpression(sp, r_exp))
		return true;

	delete r_exp;
	t_retry.Undo();
	return MCExecContextParseWholeExpression(sp, r_exp);
}

void MCExecContext::eval(MCExecContext &ctxt, MCStringRef p_expression, MCValueRef &r_value, bool p_text)
{
	MCScriptPoint sp(ctxt, p_expression);
	sp.setliteralarrays(!p_text);
	sp.sethandler(ctxt.GetHandler());
	MCExpression *exp = NULL;

	if (MCExecContextParseExpression(sp, exp))
		ctxt.EvalExprAsValueRef(exp, EE_HANDLER_BADEXP, r_value);
	else
		ctxt.Throw();

	delete exp;
}

void MCExecContext::eval_ctxt(MCExecContext &ctxt, MCStringRef p_expression, MCExecValue& r_value, bool p_text)
{
	MCScriptPoint sp(ctxt, p_expression);
	sp.setliteralarrays(!p_text);
	sp.sethandler(ctxt.GetHandler());
	MCExpression *exp = NULL;

	if (MCExecContextParseExpression(sp, exp))
		ctxt.EvaluateExpression(exp, EE_HANDLER_BADEXP, r_value);
	else
		ctxt.Throw();

	delete exp;
}

// OXT-Beyond: the statements of a "do" script, parsed as doscript runs them
static Exec_stat MCExecContextParseDo(MCScriptPoint &sp, MCStringRef p_script, uinteger_t p_line, uinteger_t p_pos, MCStatement *&statements, uint32 &count)
{
	MCStatement *curstatement = NULL;
	MCStatement *newstatement = NULL;
	Symbol_type type;
	const LT *te;
	Exec_stat stat = ES_NORMAL;
	statements = NULL;
	count = 0;
	while (stat == ES_NORMAL)
	{
		switch (sp.next(type))
		{
		case PS_NORMAL:
			if (type == ST_ID)
				if (sp.lookup(SP_COMMAND, te) != PS_NORMAL)
					newstatement = new (nothrow) MCComref(sp.gettoken_nameref());
				else
				{
					if (te->type != TT_STATEMENT)
					{
						MCeerror->add(EE_DO_NOTCOMMAND, p_line, p_pos, sp.gettoken_stringref());
						stat = ES_ERROR;
					}
					else
						newstatement = MCN_new_statement(te->which);
				}
			else
			{
				MCeerror->add(EE_DO_NOCOMMAND, p_line, p_pos, sp.gettoken_stringref());
				stat = ES_ERROR;
			}
			if (stat == ES_NORMAL)
			{
				if (curstatement == NULL)
					statements = curstatement = newstatement;
				else
				{
					curstatement->setnext(newstatement);
					curstatement = newstatement;
				}
				if (curstatement->parse(sp) != PS_NORMAL)
				{
					MCeerror->add(EE_DO_BADCOMMAND, p_line, p_pos, p_script);
					stat = ES_ERROR;
				}
				count += curstatement->linecount();
			}
			break;
		case PS_EOL:
			if (sp.skip_eol() != PS_NORMAL)
			{
				MCeerror->add(EE_DO_BADLINE, p_line, p_pos, p_script);
				stat = ES_ERROR;
			}
			break;
		case PS_EOF:
			stat = ES_PASS;
			break;
		default:
			stat = ES_ERROR;
		}
	}
	return stat;
}

void MCExecContext::doscript(MCExecContext &ctxt, MCStringRef p_script, uinteger_t p_line, uinteger_t p_pos, bool p_text)
{
	MCScriptPoint sp(ctxt, p_script);
	sp.setliteralarrays(!p_text);
	MCStatement *statements = NULL;
	Exec_stat stat;
	bool oldexplicit = MCexplicitvariables;
	MCexplicitvariables = false;
	uint32 count = 0;
	sp.setline(p_line - 1);

	{
		MCNewSyntaxRetry t_retry(sp);
		stat = MCExecContextParseDo(sp, p_script, p_line, p_pos, statements, count);
		if (stat == ES_ERROR && t_retry.Again())
		{
			deletestatements(statements);
			stat = MCExecContextParseDo(sp, p_script, p_line, p_pos, statements, count);
			if (stat == ES_ERROR)
			{
				deletestatements(statements);
				t_retry.Undo();
				stat = MCExecContextParseDo(sp, p_script, p_line, p_pos, statements, count);
			}
		}
	}
	MCexplicitvariables = oldexplicit;

	if (stat == ES_ERROR)
	{
		deletestatements(statements);
		ctxt.Throw();
		return;
	}

	MCExecContext ctxt2(ctxt);
	while (statements != NULL)
	{
		statements->exec_ctxt(ctxt2);
		stat = ctxt2.GetExecStat();
		if (stat == ES_ERROR)
		{
			deletestatements(statements);
			MCeerror->add(EE_DO_BADEXEC, p_line, p_pos, p_script);
			ctxt.Throw();
			return;
		}
		if (MCexitall || stat != ES_NORMAL)
		{
			deletestatements(statements);
			if (stat == ES_ERROR)
				ctxt.Throw();
			return;
		}
		else
		{
			MCStatement *tsptr = statements;
			statements = statements->getnext();
			delete tsptr;
		}
	}
	if (MCscreen->abortkey())
	{
		MCeerror->add(EE_DO_ABORT, p_line, p_pos);
		ctxt.Throw();
		return;
	}
}

// EvalExprAs family (exec.cpp): evaluate the expression as type T via
// MCExpression::eval<T> -> eval_typed -> MCExecTypeConvertAndReleaseAlways.
template <typename T>
static bool EvalExprAs(MCExecContext* self, MCExpression *p_expr, Exec_errors p_error, T& r_value)
{
	MCAssert(p_expr != nil);

	p_expr->eval(*self, r_value);

	if (!self->HasError())
		return true;

	self->LegacyThrow(p_error);
	return false;
}

bool MCExecContext::EvalExprAsBooleanRef(MCExpression *p_expr, Exec_errors p_error, MCBooleanRef& r_value) { return EvalExprAs(this, p_expr, p_error, r_value); }
bool MCExecContext::EvalExprAsStringRef(MCExpression *p_expr, Exec_errors p_error, MCStringRef& r_value)   { return EvalExprAs(this, p_expr, p_error, r_value); }
bool MCExecContext::EvalExprAsNameRef(MCExpression *p_expr, Exec_errors p_error, MCNameRef& r_value)       { return EvalExprAs(this, p_expr, p_error, r_value); }
bool MCExecContext::EvalExprAsDataRef(MCExpression *p_expr, Exec_errors p_error, MCDataRef& r_value)       { return EvalExprAs(this, p_expr, p_error, r_value); }
bool MCExecContext::EvalExprAsArrayRef(MCExpression *p_expr, Exec_errors p_error, MCArrayRef& r_value)     { return EvalExprAs(this, p_expr, p_error, r_value); }
bool MCExecContext::EvalExprAsNumberRef(MCExpression *p_expr, Exec_errors p_error, MCNumberRef& r_value)   { return EvalExprAs(this, p_expr, p_error, r_value); }
bool MCExecContext::EvalExprAsBool(MCExpression *p_expr, Exec_errors p_error, bool& r_value)               { return EvalExprAs(this, p_expr, p_error, r_value); }
bool MCExecContext::EvalExprAsChar(MCExpression *p_expr, Exec_errors p_error, char_t& r_value)             { return EvalExprAs(this, p_expr, p_error, r_value); }
bool MCExecContext::EvalExprAsPoint(MCExpression *p_expr, Exec_errors p_error, MCPoint& r_value)           { return EvalExprAs(this, p_expr, p_error, r_value); }
bool MCExecContext::EvalExprAsColor(MCExpression *p_expr, Exec_errors p_error, MCColor& r_value)           { return EvalExprAs(this, p_expr, p_error, r_value); }
bool MCExecContext::EvalExprAsRectangle(MCExpression *p_expr, Exec_errors p_error, MCRectangle& r_value)   { return EvalExprAs(this, p_expr, p_error, r_value); }

////////////////////////////////////////////////////////////////////////////////
// The ConvertTo*/TryTo*/EvalOptional* family, copied from exec.cpp
// (see exec-core.cpp header). TryToEvaluate* are simplified above.

// ForceToString/ForceToBoolean (exec.cpp)

bool MCExecContext::ForceToString(MCValueRef p_value, MCStringRef& r_string)
{
    return ConvertToString(p_value, r_string);
}

bool MCExecContext::ForceToBoolean(MCValueRef p_value, MCBooleanRef& r_boolean)
{
    return ConvertToBoolean(p_value, r_boolean);
}

////////////////////////////////////////////////////////////////////////////////

// OXT-Beyond: whether the object whose script runs is in a stack whose
//   hyperTalkCompatible is true (MCStack::ishypertalkcompatible), where
//   numbers follow HyperCard's arithmetic (MCMathHyperTalkResult) and are

// NAN(nnn) reader used by ConvertToNumber (exec.cpp static)

static void MCExecReadHyperTalkNAN(MCStringRef p_string, real64_t& x_number)
{
	MCAutoStringRefAsCString t_cstring;
	if (!t_cstring . Lock(p_string))
		return;
	const char *t_chars = *t_cstring;
	uindex_t t_length = t_cstring . Size();
	uindex_t t_index = 0;
	// with spaces around it, as MCTypeConvertStringToReal allows
	while (t_index < t_length && isspace((uint8_t)t_chars[t_index]))
		t_index++;
	bool t_negative = t_index < t_length && t_chars[t_index] == '-';
	if (t_index < t_length && (t_chars[t_index] == '-' || t_chars[t_index] == '+'))
		t_index++;
	if (t_length - t_index < 5 ||
		tolower((uint8_t)t_chars[t_index]) != 'n' ||
		tolower((uint8_t)t_chars[t_index + 1]) != 'a' ||
		tolower((uint8_t)t_chars[t_index + 2]) != 'n' ||
		t_chars[t_index + 3] != '(')
		return;
	t_index += 4;
	uint32_t t_code = 0;
	while (t_index < t_length && isdigit((uint8_t)t_chars[t_index]) && t_code <= 255)
		t_code = t_code * 10 + (t_chars[t_index++] - '0');
	if (t_index >= t_length || t_chars[t_index++] != ')' || t_code == 0 || t_code > 255)
		return;
	while (t_index < t_length && isspace((uint8_t)t_chars[t_index]))
		t_index++;
	if (t_index != t_length)
		return;
	uint64_t t_bits = 0x7FF8000000000000ULL | t_code;
	if (t_negative)
		t_bits |= 0x8000000000000000ULL;
	memcpy(&x_number, &t_bits, sizeof(x_number));
}

// ConvertToNumber .. ConvertToNumberOrArray (exec.cpp)

bool MCExecContext::ConvertToNumber(MCValueRef p_value, MCNumberRef& r_number)
{
    switch(MCValueGetTypeCode(p_value))
    {
    case kMCValueTypeCodeNull:
        return MCNumberCreateWithInteger(0, r_number);
    case kMCValueTypeCodeBoolean:
    case kMCValueTypeCodeArray:
    case kMCValueTypeCodeList:
        break;
    case kMCValueTypeCodeNumber:
        return MCValueCopy(p_value, (MCValueRef&)r_number);
    case kMCValueTypeCodeName:
        {
            double t_number;
            t_number = 0.0;
            // SN-2014-04-28 [[ StonCache ]]
            // Fetches the numeric value in case it exists, or stores the one therefore computed otherwise
            if (MCStringGetLength(MCNameGetString((MCNameRef)p_value)) != 0 &&
                    !MCStringGetNumericValue(MCNameGetString((MCNameRef)p_value), t_number))
            {
                // A string which has already failed to convert is not parsed
                // again. As with the numeric value, this is only relied on
                // when octals are not being converted.
                if (!m_convertoctals && MCStringIsNotNumeric(MCNameGetString((MCNameRef)p_value)))
                    break;

                if (!MCTypeConvertStringToReal(MCNameGetString((MCNameRef)p_value), t_number, m_convertoctals))
                {
                    if (!m_convertoctals)
                        MCStringSetIsNotNumeric(MCNameGetString((MCNameRef)p_value));
                    break;
                }

                // OXT-Beyond: HyperCard's NAN(036) (MCExecReadHyperTalkNAN)
                if (MCS_isnan(t_number) && IsHyperTalkCompatible())
                    MCExecReadHyperTalkNAN(MCNameGetString((MCNameRef)p_value), t_number);

                // Converting to octals doesn't generate the 10-based number stored in the string
                if (!m_convertoctals)
                    MCStringSetNumericValue(MCNameGetString((MCNameRef)p_value), t_number);
            }

            return MCNumberCreateWithReal(t_number, r_number);
        }
    case kMCValueTypeCodeString:
        {
            double t_number;
            t_number = 0.0;
            // SN-2014-04-28 [[ StonCache ]]
            // Fetches the numeric value in case it exists, or stores the one therefore computed otherwise
            if (MCStringGetLength((MCStringRef)p_value) != 0 && !MCStringGetNumericValue((MCStringRef)p_value, t_number))
            {
                // As above: do not parse a string again once it has failed.
                if (!m_convertoctals && MCStringIsNotNumeric((MCStringRef)p_value))
                    break;

                if (!MCTypeConvertStringToReal((MCStringRef)p_value, t_number, m_convertoctals))
                {
                    if (!m_convertoctals)
                        MCStringSetIsNotNumeric((MCStringRef)p_value);
                    break;
                }

                // OXT-Beyond: HyperCard's NAN(036) (MCExecReadHyperTalkNAN)
                if (MCS_isnan(t_number) && IsHyperTalkCompatible())
                    MCExecReadHyperTalkNAN((MCStringRef)p_value, t_number);

                // Converting to octals doesn't generate the 10-based number stored in the string
                if (!m_convertoctals)
                    MCStringSetNumericValue((MCStringRef)p_value, t_number);
            }

            return MCNumberCreateWithReal(t_number, r_number);
        }
    case kMCValueTypeCodeData:
        {
            double t_number;
            t_number = 0.0;
            if (!MCTypeConvertDataToReal((MCDataRef)p_value, t_number, m_convertoctals))
                break;

            return MCNumberCreateWithReal(t_number, r_number);
        }
    default:
        break;
    }

    return false;
}

bool MCExecContext::ConvertToReal(MCValueRef p_value, real64_t& r_double)
{
	MCAutoNumberRef t_number;
    if (!ConvertToNumber(p_value, &t_number))
		return false;
	r_double = MCNumberFetchAsReal(*t_number);
	return true;
}

// SN-2014-12-03: [[ Bug 14147 ]] Array conversion is not always permissive, neither always strict
bool MCExecContext::ConvertToArray(MCValueRef p_value, MCArrayRef &r_array, bool p_strict)
{
    if (MCValueIsEmpty(p_value))
    {
        r_array = MCValueRetain(kMCEmptyArray);
        return true;
    }

	if (MCValueGetTypeCode(p_value) != kMCValueTypeCodeArray)
    {
        // FG-2014-10-21: [[ Bugfix 13724 ]] The legacy behavior requires that
        // anything that can be converted to a string will convert to an empty
        // array (for example, 'the extents of "foo"' should return empty
        // rather than throwing an error).
        MCAutoStringRef t_ignored;
        // SN-2014-12-03: [[ Bug 14147 ]] Do not try the string conversion if the
        if (!p_strict && ConvertToString(p_value, &t_ignored))
        {
            r_array = MCValueRetain(kMCEmptyArray);
            return true;
        }

        return false;
    }

    r_array = MCValueRetain((MCArrayRef)p_value);
	return true;
}

bool MCExecContext::ConvertToInteger(MCValueRef p_value, integer_t& r_integer)
{
	MCAutoNumberRef t_number;
    if (!ConvertToNumber(p_value, &t_number))
		return false;
	r_integer = MCNumberFetchAsInteger(*t_number);
	return true;
}

bool MCExecContext::ConvertToUnsignedInteger(MCValueRef p_value, uinteger_t& r_integer)
{
	MCAutoNumberRef t_number;
    if (!ConvertToNumber(p_value, &t_number))
		return false;
	r_integer = MCNumberFetchAsUnsignedInteger(*t_number);
	return true;
}

bool MCExecContext::ConvertToBoolean(MCValueRef p_value, MCBooleanRef &r_boolean)
{
    switch(MCValueGetTypeCode(p_value))
    {
    case kMCValueTypeCodeBoolean:
        r_boolean = MCValueRetain((MCBooleanRef)p_value);
        return true;
    case kMCValueTypeCodeNull:
    case kMCValueTypeCodeArray:
    case kMCValueTypeCodeNumber:
    case kMCValueTypeCodeList:
        break;
    case kMCValueTypeCodeName:
        if (MCStringIsEqualTo(MCNameGetString((MCNameRef)p_value), kMCTrueString, kMCStringOptionCompareCaseless))
        {
            r_boolean = MCValueRetain(kMCTrue);
            return true;
        }

        if (MCStringIsEqualTo(MCNameGetString((MCNameRef)p_value), kMCFalseString, kMCStringOptionCompareCaseless))
        {
            r_boolean = MCValueRetain(kMCFalse);
            return true;
        }
        break;
    case kMCValueTypeCodeString:
        if (MCStringIsEqualTo((MCStringRef)p_value, kMCTrueString, kMCStringOptionCompareCaseless))
        {
            r_boolean = MCValueRetain(kMCTrue);
            return true;
        }

        if (MCStringIsEqualTo((MCStringRef)p_value, kMCFalseString, kMCStringOptionCompareCaseless))
        {
            r_boolean = MCValueRetain(kMCFalse);
            return true;
        }
        break;
    case kMCValueTypeCodeData:
        {
            MCAutoStringRef t_string;
            if (MCStringDecode((MCDataRef)p_value, kMCStringEncodingNative, false, &t_string))
                return ConvertToBoolean(*t_string, r_boolean);
            else
                break;
        }
    }

    return false;
}

bool MCExecContext::ConvertToMutableString(MCValueRef p_value, MCStringRef& r_string)
{
    MCAutoStringRef t_string;
    if (!ConvertToString(p_value, &t_string))
        return false;

    return MCStringMutableCopy(*t_string, r_string);
}

bool MCExecContext::ConvertToNumberOrArray(MCExecValue& x_value)
{
    switch(x_value . type)
    {
    case kMCExecValueTypeNone:
        // Returns 0 - since we are trying to get a number from something non-assigned
        MCExecTypeRelease(x_value);
        x_value . double_value = 0.0;
        x_value . type = kMCExecValueTypeDouble;
        return true;

    case kMCExecValueTypeValueRef:
    case kMCExecValueTypeBooleanRef:
    case kMCExecValueTypeStringRef:
    case kMCExecValueTypeNameRef:
    case kMCExecValueTypeDataRef:
    case kMCExecValueTypeNumberRef:
    {
        double t_real;
        if (!ConvertToReal(x_value . valueref_value, t_real))
        {
            MCAutoArrayRef t_array;
            // SN-2014-12-03: [[ Bug 14147 ]] An array should not be returned if the
            //  value is neither empty or an array.
            if (!ConvertToArray(x_value . valueref_value, &t_array, true))
                return false;

            MCValueRelease(x_value . valueref_value);
            MCExecValueTraits<MCArrayRef>::set(x_value, MCValueRetain(*t_array));
            return true;
        }

        MCValueRelease(x_value . valueref_value);
        MCExecValueTraits<double>::set(x_value, t_real);
        return true;
    }

    case kMCExecValueTypeUInt:
        MCExecValueTraits<double>::set(x_value, (double)x_value . uint_value);
        return true;

    case kMCExecValueTypeInt:
        MCExecValueTraits<double>::set(x_value, (double)x_value . int_value);
        return true;

    case kMCExecValueTypeFloat:
        MCExecValueTraits<double>::set(x_value, (double)x_value . float_value);
        return true;

    case kMCExecValueTypeArrayRef:
    case kMCExecValueTypeDouble:
        return true;

    case kMCExecValueTypeBool:
    case kMCExecValueTypeChar:
    case kMCExecValueTypePoint:
    case kMCExecValueTypeColor:
    case kMCExecValueTypeRectangle:
	default:
        return false;
    }
}


// ConvertToChar .. FormatLegacyColor (exec.cpp)

bool MCExecContext::ConvertToChar(MCValueRef p_value, char_t& r_char)
{
    MCAutoStringRef t_string;
    if (!ConvertToString(p_value, &t_string) || MCStringGetLength(*t_string) > 1)
        return false;

    r_char = MCStringGetNativeCharAtIndex(*t_string, 0);
    return true;
}

bool MCExecContext::ConvertToLegacyColor(MCValueRef p_value, MCColor& r_color)
{
    MCAutoStringRef t_string;
	return ConvertToString(p_value, &t_string) && MCscreen -> parsecolor(*t_string, r_color);
}

bool MCExecContext::ConvertToBool(MCValueRef p_value, bool& r_bool)
{
    if ((MCBooleanRef)p_value == kMCTrue)
    {
        r_bool = true;
        return true;
    }

    MCAutoBooleanRef t_boolean;
    if (ConvertToBoolean(p_value, &t_boolean))
    {
        r_bool = *t_boolean == kMCTrue;
        return true;
    }

    return false;
}

bool MCExecContext::ConvertToLegacyPoint(MCValueRef p_value, MCPoint& r_point)
{
    MCAutoStringRef t_string;
	return ConvertToString(p_value, &t_string) && MCU_stoi2x2(*t_string, r_point . x, r_point . y);
}

bool MCExecContext::ConvertToLegacyRectangle(MCValueRef p_value, MCRectangle& r_rect)
{
    MCAutoStringRef t_string;
	int16_t t_left, t_top, t_right, t_bottom;
	if (ConvertToString(p_value, &t_string) &&
		MCU_stoi2x4(*t_string, t_left, t_top, t_right, t_bottom))
	{
		r_rect . x = t_left;
		r_rect . y = t_top;
        // AL-2014-05-13: [[ Bug 12288 ]] Ensure width and height don't underflow.
		r_rect . width = MCU_max(1, t_right - t_left);
		r_rect . height = MCU_max(1, t_bottom - t_top);

		return true;
	}

	return false;
}

////////////////////////////////////////////////////////////////////////////////

bool MCExecContext::FormatReal(real64_t p_real, MCStringRef& r_value)
{
	// PoC: IsHyperTalkCompatible() is always false here (no MCObject),
	// so the HyperTalk INF/NAN spelling branch is never taken.
	return MCU_r8tos(p_real, GetNumberFormatWidth(), GetNumberFormatTrailing(), GetNumberFormatForce(), r_value);
}

bool MCExecContext::FormatInteger(integer_t p_integer, MCStringRef& r_value)
{
	return MCStringFormat(r_value, "%d", p_integer);
}

bool MCExecContext::FormatUnsignedInteger(uinteger_t p_integer, MCStringRef& r_value)
{
	return MCStringFormat(r_value, "%u", p_integer);
}

bool MCExecContext::FormatLegacyColor(MCColor p_color, MCStringRef& r_value)
{
    return MCU_format_color(p_color, r_value);
}

////////////////////////////////////////////////////////////////////////////////

// TryToConvert* + CopyElementAs* (exec.cpp)

bool MCExecContext::TryToConvertToUnsignedInteger(MCValueRef p_value, bool& r_converted, uinteger_t &r_integer)
{
    r_converted = ConvertToUnsignedInteger(p_value, r_integer);
	return true;
}

bool MCExecContext::TryToConvertToReal(MCValueRef p_value, bool& r_converted, real64_t& r_real)
{
    r_converted = ConvertToReal(p_value, r_real);
	return true;
}

bool MCExecContext::TryToConvertToLegacyColor(MCValueRef p_value, bool& r_converted, MCColor& r_color)
{
	MCAutoStringRef t_string;
    if (ConvertToString(p_value, &t_string) &&
		MCscreen -> parsecolor(*t_string, r_color))
	{
		r_converted = true;
		return true;
	}
	else
		r_converted = false;

	return true;
}

bool MCExecContext::TryToConvertToLegacyPoint(MCValueRef p_value, bool& r_converted, MCPoint& r_point)
{
	MCAutoStringRef t_string;
    if (ConvertToString(p_value, &t_string) &&
		MCU_stoi2x2(*t_string, r_point . x, r_point . y))
	{
		r_converted = true;
		return true;
	}
	else
		r_converted = false;

	return true;
}

bool MCExecContext::TryToConvertToLegacyRectangle(MCValueRef p_value, bool& r_converted, MCRectangle& r_rect)
{
	MCAutoStringRef t_string;
	int16_t t_left, t_top, t_right, t_bottom;
    if (ConvertToString(p_value, &t_string) &&
		MCU_stoi2x4(*t_string, t_left, t_top, t_right, t_bottom))
	{
		r_rect . x = t_left;
		r_rect . y = t_top;
		r_rect . width = t_right - t_left;
		r_rect . height = t_bottom - t_top;

		r_converted = true;

		return true;
	}
	else
		r_converted = false;

	return true;
}

///////////////////////////////////////////////////////////////////////////////

bool MCExecContext::CopyElementAsBoolean(MCArrayRef p_array, MCNameRef p_key, bool p_case_sensitive, MCBooleanRef &r_boolean)
{
	MCValueRef t_val = nil;
	if (!MCArrayFetchValue(p_array, p_case_sensitive, p_key, t_val))
		return false;
	return (ConvertToBoolean(t_val, r_boolean));
}

bool MCExecContext::CopyElementAsString(MCArrayRef p_array, MCNameRef p_key, bool p_case_sensitive, MCStringRef &r_string)
{
	MCValueRef t_val = nil;
	if (!MCArrayFetchValue(p_array, p_case_sensitive, p_key, t_val))
		return false;
	return (ConvertToString(t_val, r_string));
}

bool MCExecContext::CopyElementAsNumber(MCArrayRef p_array, MCNameRef p_key, bool p_case_sensitive, MCNumberRef &r_number)
{
	MCValueRef t_val = nil;
	if (!MCArrayFetchValue(p_array, p_case_sensitive, p_key, t_val))
		return false;
	return (ConvertToNumber(t_val, r_number));
}

bool MCExecContext::CopyElementAsInteger(MCArrayRef p_array, MCNameRef p_key, bool p_case_sensitive, integer_t &r_integer)
{
	MCValueRef t_val = nil;
	if (!MCArrayFetchValue(p_array, p_case_sensitive, p_key, t_val))
		return false;
	return (ConvertToInteger(t_val, r_integer));
}

bool MCExecContext::CopyElementAsUnsignedInteger(MCArrayRef p_array, MCNameRef p_key, bool p_case_sensitive, uinteger_t &r_integer)
{
	MCValueRef t_val = nil;
	if (!MCArrayFetchValue(p_array, p_case_sensitive, p_key, t_val))
		return false;
	return (ConvertToUnsignedInteger(t_val, r_integer));
}

bool MCExecContext::CopyElementAsReal(MCArrayRef p_array, MCNameRef p_key, bool p_case_sensitive, real64_t &r_real)
{
	MCValueRef t_val = nil;
	if (!MCArrayFetchValue(p_array, p_case_sensitive, p_key, t_val))
		return false;
	return (ConvertToReal(t_val, r_real));
}

bool MCExecContext::CopyElementAsArray(MCArrayRef p_array, MCNameRef p_key, bool p_case_sensitive, MCArrayRef &r_array)
{
	MCValueRef t_val = nil;
	if (!MCArrayFetchValue(p_array, p_case_sensitive, p_key, t_val))
		return false;
	return (ConvertToArray(t_val, r_array));
}

bool MCExecContext::CopyElementAsStringArray(MCArrayRef p_array, MCNameRef p_key, bool p_case_sensitive, MCArrayRef &r_string_array)
{
	MCAutoStringRef t_string;
	if (!CopyElementAsString(p_array, p_key, p_case_sensitive, &t_string))
		return false;

	MCAutoArrayRef t_string_array;
	if (!MCStringSplit(*t_string, MCSTR("\n"), nil, kMCStringOptionCompareExact, &t_string_array))
		return false;

	r_string_array = MCValueRetain(*t_string_array);
	return true;
}

bool MCExecContext::CopyElementAsFilepath(MCArrayRef p_array, MCNameRef p_key, bool p_case_sensitive, MCStringRef &r_path)
{
	MCAutoStringRef t_string, t_path;
	if (!CopyElementAsString(p_array, p_key, p_case_sensitive, &t_string))
		return false;

	if (!MCS_resolvepath(*t_string, &t_path))
		return false;

	r_path = MCValueRetain(*t_path);
	return true;
}

bool MCExecContext::CopyElementAsFilepathArray(MCArrayRef p_array, MCNameRef p_key, bool p_case_sensitive, MCArrayRef &r_path_array)
{
	MCAutoArrayRef t_array;
	if (!CopyElementAsStringArray(p_array, p_key, p_case_sensitive, &t_array))
		return false;

	MCAutoArrayRef t_path_array;
	if (!MCArrayCreateMutable(&t_path_array))
		return false;

	for (uindex_t i = 0; i < MCArrayGetCount(*t_array); i++)
	{
		MCValueRef t_val;
        if (!MCArrayFetchValueAtIndex(*t_array, i + 1, t_val))
			return false;

		MCAutoStringRef t_path;
		if (!MCS_resolvepath((MCStringRef)t_val, &t_path))
			return false;

        if (!MCArrayStoreValueAtIndex(*t_path_array, i + 1, *t_path))
			return false;
	}

	r_path_array = MCValueRetain(*t_path_array);
	return true;
}


bool MCExecContext::CopyElementAsEnum(MCArrayRef p_array, MCNameRef p_key, bool p_case_sensitive, MCExecEnumTypeInfo *p_enum_type_info, intenum_t &r_intenum)
{
	MCValueRef t_val = nil;
	if (!MCArrayFetchValue(p_array, p_case_sensitive, p_key, t_val))
		return false;

	MCExecValue t_value;
	t_value . valueref_value = MCValueRetain(t_val);
	t_value . type = kMCExecValueTypeValueRef;

	MCExecParseEnum(*this, p_enum_type_info, t_value, r_intenum);
	return true;
}


////////////////////////////////////////////////////////////////////////////////

bool MCExecContext::CopyOptElementAsBoolean(MCArrayRef p_array, MCNameRef p_name, bool p_case_sensitive, MCBooleanRef &r_boolean)
{
	MCValueRef t_val;
	if (!MCArrayFetchValue(p_array, p_case_sensitive, p_name, t_val))
	{
		r_boolean = MCValueRetain(kMCFalse);
		return true;
	}

	return CopyElementAsBoolean(p_array, p_name, p_case_sensitive, r_boolean);
}

bool MCExecContext::CopyOptElementAsString(MCArrayRef p_array, MCNameRef p_name, bool p_case_sensitive, MCStringRef &r_string)
{
	MCValueRef t_val;
	if (!MCArrayFetchValue(p_array, p_case_sensitive, p_name, t_val))
	{
		r_string = MCValueRetain(kMCEmptyString);
		return true;
	}

	return CopyElementAsString(p_array, p_name, p_case_sensitive, r_string);
}

bool MCExecContext::CopyOptElementAsStringArray(MCArrayRef p_array, MCNameRef p_name, bool p_case_sensitive, MCArrayRef &r_string_array)
{
	MCValueRef t_val;
	if (!MCArrayFetchValue(p_array, p_case_sensitive, p_name, t_val))
	{
		r_string_array = MCValueRetain(kMCEmptyArray);
		return true;
	}

	return CopyElementAsStringArray(p_array, p_name, p_case_sensitive, r_string_array);
}

bool MCExecContext::CopyOptElementAsFilepath(MCArrayRef p_array, MCNameRef p_name, bool p_case_sensitive, MCStringRef &r_path)
{
	MCValueRef t_val;
	if (!MCArrayFetchValue(p_array, p_case_sensitive, p_name, t_val))
	{
		r_path = MCValueRetain(kMCEmptyString);
		return true;
	}

	return CopyElementAsFilepath(p_array, p_name, p_case_sensitive, r_path);
}

bool MCExecContext::CopyOptElementAsFilepathArray(MCArrayRef p_array, MCNameRef p_name, bool p_case_sensitive, MCArrayRef &r_path_array)
{
	MCValueRef t_val;
	if (!MCArrayFetchValue(p_array, p_case_sensitive, p_name, t_val))
	{
		r_path_array = MCValueRetain(kMCEmptyArray);
		return true;
	}

	return CopyElementAsFilepathArray(p_array, p_name, p_case_sensitive, r_path_array);
}

bool MCExecContext::CopyOptElementAsArray(MCArrayRef p_array, MCNameRef p_key, bool p_case_sensitive, MCArrayRef &r_array)
{
	MCValueRef t_val = nil;
	if (!MCArrayFetchValue(p_array, p_case_sensitive, p_key, t_val))
    {
        r_array = MCValueRetain(kMCEmptyArray);
        return true;
    }
	return (ConvertToArray(t_val, r_array));
}

////////////////////////////////////////////////////////////////////////////////

bool FormatUnsignedInteger(uinteger_t p_integer, MCStringRef& r_output)
{
	return MCStringFormat(r_output, "%d", p_integer);
}


////////////////////////////////////////////////////////////////////////////////

// EvalExprAsStrictNumber/EvalExprAsNumber templates + strict wrappers (exec.cpp)

template <typename T>
static bool EvalExprAsStrictNumber(MCExecContext* self, MCExpression *p_expr, Exec_errors p_error, MCExecValueType p_type, T& r_value)
{
	MCAssert(p_expr != nil);

    MCExecValue t_value;

	p_expr -> eval_ctxt(*self, t_value);

    if (t_value . type == kMCExecValueTypeNone
        || (MCExecTypeIsValueRef(t_value . type) && MCValueIsEmpty(t_value . valueref_value)))
    {
        self -> LegacyThrow(p_error);
        return false;
    }

    if (!self -> HasError())
        MCExecTypeConvertAndReleaseAlways(*self, t_value . type, &t_value, p_type, &r_value);

	if (!self -> HasError())
		return true;

	self -> LegacyThrow(p_error);

	return false;
}

bool MCExecContext::EvalExprAsStrictUInt(MCExpression *p_expr, Exec_errors p_error, uinteger_t& r_value) { return EvalExprAsStrictNumber(this, p_expr, p_error, kMCExecValueTypeUInt, r_value); }

bool MCExecContext::EvalExprAsStrictInt(MCExpression *p_expr, Exec_errors p_error, integer_t& r_value) { return EvalExprAsStrictNumber(this, p_expr, p_error, kMCExecValueTypeInt, r_value); }

template <typename T>
static bool EvalExprAsNumber(MCExecContext* self, MCExpression *p_expr, Exec_errors p_error, MCExecValueType p_type, T& r_value)
{
	MCAssert(p_expr != nil);

    MCExecValue t_value;

	p_expr -> eval_ctxt(*self, t_value);

    if (!self -> HasError())
        MCExecTypeConvertAndReleaseAlways(*self, t_value . type, &t_value, p_type, &r_value);

	if (!self -> HasError())
		return true;

	self -> LegacyThrow(p_error);

	return false;
}

// EvalOptionalExprAs family + TryToEvalExprAsArrayRef + number wrappers + NonStrictBool (exec.cpp)

template <typename T>
static bool EvalOptionalExprAs(MCExecContext* self, MCExpression *p_expr, T p_default, Exec_errors p_error, T& r_value)
{
	if (p_expr == nil)
	{
		r_value = MCExecValueTraits<T>::retain(p_default);
		return true;
	}

    return EvalExprAs(self, p_expr, p_error, r_value);
}

bool MCExecContext::EvalOptionalExprAsValueRef(MCExpression *p_expr, MCValueRef p_default, Exec_errors p_error, MCValueRef& r_value)       { return EvalOptionalExprAs(this, p_expr, p_default, p_error, r_value); }
bool MCExecContext::EvalOptionalExprAsBooleanRef(MCExpression *p_expr, MCBooleanRef p_default, Exec_errors p_error, MCBooleanRef& r_value) { return EvalOptionalExprAs(this, p_expr, p_default, p_error, r_value); }
bool MCExecContext::EvalOptionalExprAsStringRef(MCExpression *p_expr, MCStringRef p_default, Exec_errors p_error, MCStringRef& r_value)    { return EvalOptionalExprAs(this, p_expr, p_default, p_error, r_value); }
bool MCExecContext::EvalOptionalExprAsNameRef(MCExpression *p_expr, MCNameRef p_default, Exec_errors p_error, MCNameRef& r_value)          { return EvalOptionalExprAs(this, p_expr, p_default, p_error, r_value); }
bool MCExecContext::EvalOptionalExprAsDataRef(MCExpression *p_expr, MCDataRef p_default, Exec_errors p_error, MCDataRef& r_value)          { return EvalOptionalExprAs(this, p_expr, p_default, p_error, r_value); }
bool MCExecContext::EvalOptionalExprAsArrayRef(MCExpression *p_expr, MCArrayRef p_default, Exec_errors p_error, MCArrayRef& r_value)       { return EvalOptionalExprAs(this, p_expr, p_default, p_error, r_value); }
bool MCExecContext::EvalOptionalExprAsNumberRef(MCExpression *p_expr, MCNumberRef p_default, Exec_errors p_error, MCNumberRef& r_value)    { return EvalOptionalExprAs(this, p_expr, p_default, p_error, r_value); }
bool MCExecContext::EvalOptionalExprAsUInt(MCExpression *p_expr, uinteger_t p_default, Exec_errors p_error, uinteger_t& r_value)           { return EvalOptionalExprAs(this, p_expr, p_default, p_error, r_value); }
bool MCExecContext::EvalOptionalExprAsInt(MCExpression *p_expr, integer_t p_default, Exec_errors p_error, integer_t& r_value)              { return EvalOptionalExprAs(this, p_expr, p_default, p_error, r_value); }
bool MCExecContext::EvalOptionalExprAsBool(MCExpression *p_expr, bool p_default, Exec_errors p_error, bool& r_value)                       { return EvalOptionalExprAs(this, p_expr, p_default, p_error, r_value); }
bool MCExecContext::EvalOptionalExprAsDouble(MCExpression *p_expr, double p_default, Exec_errors p_error, double& r_value)                 { return EvalOptionalExprAs(this, p_expr, p_default, p_error, r_value); }
bool MCExecContext::EvalOptionalExprAsChar(MCExpression *p_expr, char_t p_default, Exec_errors p_error, char_t& r_value)                   { return EvalOptionalExprAs(this, p_expr, p_default, p_error, r_value); }

template <typename T>
static bool EvalOptionalExprAsPtr(MCExecContext* self, MCExpression *p_expr, T* p_default, Exec_errors p_error, T*& r_value)
{
	if (p_expr == nil)
	{
		r_value = p_default;
		return true;
	}

	// Makes sure the return parameter isn't a nil pointer
    MCAssert(r_value != nil);

    return EvalExprAs(self, p_expr, p_error, *r_value);
}

bool MCExecContext::EvalOptionalExprAsPoint(MCExpression *p_expr, MCPoint *p_default, Exec_errors p_error, MCPoint*& r_value)              { return EvalOptionalExprAsPtr(this, p_expr, p_default, p_error, r_value); }
bool MCExecContext::EvalOptionalExprAsColor(MCExpression *p_expr, MCColor *p_default, Exec_errors p_error, MCColor*& r_value)              { return EvalOptionalExprAsPtr(this, p_expr, p_default, p_error, r_value); }
bool MCExecContext::EvalOptionalExprAsRectangle(MCExpression *p_expr, MCRectangle* p_default, Exec_errors p_error, MCRectangle*& r_value)  { return EvalOptionalExprAsPtr(this, p_expr, p_default, p_error, r_value); }


template <typename T>
static bool EvalOptionalExprAsNullable(MCExecContext* self, MCExpression *p_expr, Exec_errors p_error, T& r_value)
{
    if (p_expr == nil)
    {
        r_value = nil;
        return true;
    }

    return EvalExprAs(self, p_expr, p_error, r_value);
}

bool MCExecContext::EvalOptionalExprAsNullableStringRef(MCExpression *p_expr, Exec_errors p_error, MCStringRef &r_value) { return EvalOptionalExprAsNullable(this, p_expr, p_error, r_value); }
bool MCExecContext::EvalOptionalExprAsNullableDataRef(MCExpression *p_expr, Exec_errors p_error, MCDataRef &r_value)     { return EvalOptionalExprAsNullable(this, p_expr, p_error, r_value); }
bool MCExecContext::EvalOptionalExprAsNullableNameRef(MCExpression *p_expr, Exec_errors p_error, MCNameRef &r_value)     { return EvalOptionalExprAsNullable(this, p_expr, p_error, r_value); }
bool MCExecContext::EvalOptionalExprAsNullableArrayRef(MCExpression *p_expr, Exec_errors p_error, MCArrayRef &r_value)   { return EvalOptionalExprAsNullable(this, p_expr, p_error, r_value); }


void MCExecContext::TryToEvalExprAsArrayRef(MCExpression *p_expr, Exec_errors p_error, MCArrayRef& r_value)
{
	MCAssert(p_expr != nil);

	p_expr -> eval(*this, r_value);

	if (!HasError())
		return;

	IgnoreLastError();
	r_value = MCValueRetain(kMCEmptyArray);
}

bool MCExecContext::EvalExprAsUInt(MCExpression *p_expr, Exec_errors p_error, uinteger_t& r_value) { return EvalExprAsNumber(this, p_expr, p_error, kMCExecValueTypeUInt, r_value); }
bool MCExecContext::EvalExprAsInt(MCExpression *p_expr, Exec_errors p_error, integer_t& r_value) { return EvalExprAsNumber(this, p_expr, p_error, kMCExecValueTypeInt, r_value); }
bool MCExecContext::EvalExprAsDouble(MCExpression *p_expr, Exec_errors p_error, double& r_value) { return EvalExprAsNumber(this, p_expr, p_error, kMCExecValueTypeDouble, r_value); }

bool MCExecContext::EvalExprAsNonStrictBool(MCExpression *p_expr, Exec_errors p_error, bool& r_value)
{
    MCAssert(p_expr != nil);

	MCAutoStringRef t_value;
    p_expr -> eval(*this, &t_value);

    if (!HasError())
	{
		r_value = MCStringIsEqualTo(*t_value, kMCTrueString, kMCStringOptionCompareCaseless);
		return true;
	}

	LegacyThrow(p_error);

	return false;
}

// AL-2014-04-01: [[ Bug 12071 ]] Need to be able to fail to eval color without throwing an error.
void MCExecContext::TryToEvalOptionalExprAsColor(MCExpression *p_expr, MCColor *p_default, Exec_errors p_error, MCColor *&r_value)
{
	if (p_expr == nil)
	{
		r_value = p_default;
		return;
    }

    // Makes sure the return parameter isn't a nil pointer
    MCAssert(r_value != nil);

    if (EvalExprAs(this, p_expr, p_error, *r_value))
        return;

    IgnoreLastError();
    r_value = nil;
}

// EvalExprAsMutableStringRef + Ensure*IsAllowed (exec.cpp)

bool MCExecContext::EvalExprAsMutableStringRef(MCExpression *p_expr, Exec_errors p_error, MCStringRef& r_mutable_string)
{
    MCAutoStringRef t_string;
    if (!EvalExprAs(this, p_expr, p_error, &t_string))
        return false;

    return MCStringMutableCopy(*t_string, r_mutable_string);
}

////////////////////////////////////////////////////////////////////////////////

template<bool (&check)(uint16, uint16)>
static bool EnsureIsAllowed(MCExecContext* self)
{
	if (check(0, 0))
		return true;

	self -> Throw();

	return false;
}

bool MCExecContext::EnsurePrintingIsAllowed(void)      { return EnsureIsAllowed<MCSecureModeCheckPrinter>(this); }
bool MCExecContext::EnsureDiskAccessIsAllowed(void)    { return EnsureIsAllowed<MCSecureModeCheckDisk>(this); }
bool MCExecContext::EnsureProcessIsAllowed(void)       { return EnsureIsAllowed<MCSecureModeCheckProcess>(this); }
bool MCExecContext::EnsureNetworkAccessIsAllowed(void) { return EnsureIsAllowed<MCSecureModeCheckNetwork>(this); }
bool MCExecContext::EnsurePrivacyIsAllowed(void)       { return EnsureIsAllowed<MCSecureModeCheckPrivacy>(this); }

// GetIt/SetIt: upstream asserts a handler exists; in the PoC there
// often is none (doscript), so guard instead of asserting/crashing.
MCVarref *MCExecContext::GetIt() const
{
	if (m_curhandler != nil)
		return m_curhandler->getit();
	return nil;
}

void MCExecContext::SetItToValue(MCValueRef p_value)
{
	MCVarref *t_it = GetIt();
	if (t_it != nil)
		t_it->set(*this, p_value);
	else
	{
		debug("osmo hc stub: MCExecContext::SetItToValue with no handler");
		Throw();
	}
}

void MCExecContext::GiveValueToIt(MCExecValue& p_value)
{
	MCVarref *t_it = GetIt();
	if (t_it != nil)
		t_it->give_value(*this, p_value);
	else
	{
		MCExecTypeRelease(p_value);
		debug("osmo hc stub: MCExecContext::GiveValueToIt with no handler");
		Throw();
	}
}

void MCExecContext::SetItToEmpty(void)
{
	SetItToValue(kMCEmptyString);
}


// FindVar (exec.cpp): already nil-safe without a handler

Parse_stat MCExecContext::FindVar(MCNameRef p_name, MCVarref **r_var)
{
    Parse_stat t_stat;
    t_stat = PS_ERROR;

    if (m_curhandler != NULL)
        t_stat = m_curhandler -> findvar(p_name, r_var);
    else if (m_hlist != NULL)
    {
        // MW-2011-08-23: [[ UQL ]] We are searching in global context, so do include UQLs.
        t_stat = m_hlist -> findvar(p_name, false, r_var);
    }

    return t_stat;
}

// UserThrow (exec.cpp)

void MCExecContext::UserThrow(MCStringRef p_error)
{
	MCeerror -> copystringref(p_error, True);
	m_stat = ES_ERROR;
}

// TryToEvaluate* simplified for the PoC: upstream retries through
// the debugger (MCB_error); with no debugger, evaluate once and
// throw on failure. Semantics match the no-debugger path.
bool MCExecContext::TryToEvaluateExpression(MCExpression *p_expr, uint16 line, uint16 pos, Exec_errors p_error, MCValueRef& r_result)
{
	(void)line;
	(void)pos;
	MCAssert(p_expr != nil);
	p_expr->eval(*this, r_result);
	if (!HasError())
		return true;
	LegacyThrow(p_error);
	return false;
}

bool MCExecContext::TryToEvaluateExpressionAsDouble(MCExpression *p_expr, uint16 line, uint16 pos, Exec_errors p_error, double& r_result)
{
	(void)line;
	(void)pos;
	MCAssert(p_expr != nil);
	MCExecValue t_value;
	p_expr->eval_ctxt(*this, t_value);
	if (!HasError())
	{
		MCValueRef t_pivot = nil;
		MCExecTypeConvertAndReleaseAlways(*this, t_value.type, &t_value, kMCExecValueTypeValueRef, &t_pivot);
		if (!HasError() && ConvertToReal(t_pivot, r_result))
		{
			MCValueRelease(t_pivot);
			return true;
		}
		MCValueRelease(t_pivot);
	}
	LegacyThrow(p_error);
	return false;
}

bool MCExecContext::TryToEvaluateParameter(MCParameter *p_param, uint16 line, uint16 pos, Exec_errors p_error, MCExecValue& r_result)
{
	(void)line;
	(void)pos;
	MCAssert(p_param != nil);
	if (p_param->eval_ctxt(*this, r_result) && !HasError())
		return true;
	LegacyThrow(p_error);
	return false;
}

bool MCExecContext::TryToEvaluateExpressionAsNonStrictBool(MCExpression *p_expr, uint16 line, uint16 pos, Exec_errors p_error, bool& r_value)
{
	(void)line;
	(void)pos;
	MCAssert(p_expr != nil);
	if (EvalExprAsNonStrictBool(p_expr, p_error, r_value))
		return true;
	IgnoreLastError();
	LegacyThrow(p_error);
	return false;
}

bool MCExecContext::TryToSetVariable(MCVarref *p_var, uint16 line, uint16 pos, Exec_errors p_error, MCExecValue p_value)
{
	(void)line;
	(void)pos;
	if (p_var->give_value(*this, p_value) && !HasError())
		return true;
	LegacyThrow(p_error);
	return false;
}


// SetTheResult*/SetTheReturn* (exec.cpp), creating MCresult lazily
static MCVariable *MCResultVar(void)
{
	if (MCresult == nil)
		MCVariable::create(MCresult);
	return MCresult;
}



void MCExecContext::SetTheResultToEmpty(void)
{
	MCResultVar() -> clear();
    MCresultmode = kMCExecResultModeReturn;
}

void MCExecContext::SetTheResultToValue(MCValueRef p_value)
{
    MCResultVar() -> setvalueref(p_value);
    MCresultmode = kMCExecResultModeReturn;
}

void MCExecContext::SetTheResultToStaticCString(const char *p_cstring)
{
    MCResultVar() -> sets(p_cstring);
    MCresultmode = kMCExecResultModeReturn;
}

void MCExecContext::SetTheResultToNumber(real64_t p_value)
{
    MCResultVar() -> setnvalue(p_value);
    MCresultmode = kMCExecResultModeReturn;
}

void MCExecContext::GiveCStringToResult(char *p_cstring)
{
    MCResultVar() -> grab(p_cstring, MCCStringLength(p_cstring));
    MCresultmode = kMCExecResultModeReturn;
}

void MCExecContext::SetTheResultToCString(const char *p_string)
{
    MCResultVar() -> copysvalue(p_string);
    MCresultmode = kMCExecResultModeReturn;
}

void MCExecContext::SetTheResultToBool(bool p_bool)
{
    MCResultVar() -> sets(MCU_btos(p_bool));
    MCresultmode = kMCExecResultModeReturn;
}

void MCExecContext::SetTheReturnError(MCValueRef p_value)
{
    MCResultVar() -> setvalueref(p_value);
    MCresultmode = kMCExecResultModeReturnError;
}

void MCExecContext::SetTheReturnValue(MCValueRef p_value)
{
    MCResultVar() -> setvalueref(p_value);
    MCresultmode = kMCExecResultModeReturnValue;
}

// MCExecTypeFetchKnownNumber (exec.cpp)

bool MCExecTypeFetchKnownNumber(const MCExecValue& p_value, real64_t& r_number)
{
    switch(p_value . type)
    {
        case kMCExecValueTypeDouble:
            r_number = p_value . double_value;
            return true;

        case kMCExecValueTypeInt:
            r_number = p_value . int_value;
            return true;

        case kMCExecValueTypeUInt:
            r_number = p_value . uint_value;
            return true;

        case kMCExecValueTypeFloat:
            r_number = p_value . float_value;
            return true;

        default:
            break;
    }

    if (!MCExecTypeIsValueRef(p_value . type) ||
        p_value . valueref_value == nil)
        return false;

    // The cases here are those for which MCExecContext::ConvertToNumber
    // produces a number without having to parse anything.
    MCStringRef t_string;
    switch(MCValueGetTypeCode(p_value . valueref_value))
    {
        case kMCValueTypeCodeNumber:
            r_number = MCNumberFetchAsReal((MCNumberRef)p_value . valueref_value);
            return true;

        case kMCValueTypeCodeString:
            t_string = (MCStringRef)p_value . valueref_value;
            break;

        case kMCValueTypeCodeName:
            t_string = MCNameGetString((MCNameRef)p_value . valueref_value);
            break;

        default:
            return false;
    }

    return MCStringGetLength(t_string) != 0 &&
            MCStringGetNumericValue(t_string, r_number);
}

// Property fetch/store: property expressions are stubbed in
// MCProperty above, so these are only reached via chunk getprop on
// objects - which we do not have yet. Fail loudly.
void MCExecFetchProperty(MCExecContext& ctxt, const MCPropertyInfo *prop, void *mark, MCExecValue& r_value)
{
	(void)prop;
	(void)mark;
	(void)r_value;
	debug("osmo hc stub: MCExecFetchProperty");
	ctxt.Throw();
}

void MCExecStoreProperty(MCExecContext& ctxt, const MCPropertyInfo *prop, void *mark, MCExecValue p_value)
{
	(void)prop;
	(void)mark;
	MCExecTypeRelease(p_value);
	debug("osmo hc stub: MCExecStoreProperty");
	ctxt.Throw();
}


////////////////////////////////////////////////////////////////////////////////
// MCExecType conversions: real bodies from exec.cpp, with the
// string->number and non-string/data/name "from value-ref" cases
// stubbed (they need MCTypeConvertStringToReal / MCU_strtor8, which
// are not imported yet - see foundation-typeconvert.cpp upstream).

void MCExecTypeConvertToValueRefAndReleaseAlways(MCExecContext& ctxt, MCExecValueType p_from_type, void *p_from_value, MCValueRef& r_value)
{
	switch (p_from_type)
	{
	case kMCExecValueTypeValueRef:
	case kMCExecValueTypeArrayRef:
	case kMCExecValueTypeDataRef:
	case kMCExecValueTypeStringRef:
	case kMCExecValueTypeNameRef:
	case kMCExecValueTypeBooleanRef:
	case kMCExecValueTypeNumberRef:
		r_value = *(MCValueRef *)p_from_value;
		break;
	case kMCExecValueTypeUInt:
		if (!MCNumberCreateWithUnsignedInteger(*(uinteger_t *)p_from_value, (MCNumberRef&)r_value))
			ctxt.Throw();
		break;
	case kMCExecValueTypeInt:
		if (!MCNumberCreateWithInteger(*(integer_t *)p_from_value, (MCNumberRef&)r_value))
			ctxt.Throw();
		break;
	case kMCExecValueTypeDouble:
		if (!MCNumberCreateWithReal(*(double *)p_from_value, (MCNumberRef&)r_value))
			ctxt.Throw();
		break;
	case kMCExecValueTypeFloat:
		if (!MCNumberCreateWithReal(*(float *)p_from_value, (MCNumberRef&)r_value))
			ctxt.Throw();
		break;
	case kMCExecValueTypeColor:
		if (!MCU_format_color(*(MCColor *)p_from_value, (MCStringRef &)r_value))
			ctxt.Throw();
		break;
	case kMCExecValueTypePoint:
		if (!MCStringFormat((MCStringRef&)r_value, "%d,%d", ((MCPoint *)p_from_value)->x, ((MCPoint *)p_from_value)->y))
			ctxt.Throw();
		break;
	case kMCExecValueTypeRectangle:
		if (!MCStringFormat((MCStringRef&)r_value, "%d,%d,%d,%d", ((MCRectangle*)p_from_value)->x, ((MCRectangle *)p_from_value)->y, ((MCRectangle*)p_from_value)->x + ((MCRectangle *)p_from_value)->width, ((MCRectangle *)p_from_value)->y + ((MCRectangle *)p_from_value)->height))
			ctxt.Throw();
		break;
	case kMCExecValueTypeBool:
		r_value = MCValueRetain(*(bool *)p_from_value ? kMCTrue : kMCFalse);
		break;
	case kMCExecValueTypeChar:
		if (!MCStringCreateWithNativeChars((const char_t *)p_from_value, 1, (MCStringRef&)r_value))
			ctxt.Throw();
		break;
	case kMCExecValueTypeNone:
		r_value = MCValueRetain(kMCNull);
		break;
	default:
		ctxt.Unimplemented();
		break;
	}
}

void MCExecTypeConvertFromValueRefAndReleaseAlways(MCExecContext& ctxt, MCValueRef p_from_value, MCExecValueType p_to_type, void *p_to_value)
{
	bool t_success = true;

	switch (p_to_type)
	{
	case kMCExecValueTypeValueRef:
		*(MCValueRef *)p_to_value = p_from_value;
		return;
	case kMCExecValueTypeDataRef:
		t_success = ctxt.ConvertToData(p_from_value, *(MCDataRef *)p_to_value);
		break;
	case kMCExecValueTypeStringRef:
		t_success = ctxt.ConvertToString(p_from_value, *(MCStringRef *)p_to_value);
		break;
	case kMCExecValueTypeNameRef:
		t_success = ctxt.ConvertToName(p_from_value, *(MCNameRef *)p_to_value);
		break;
	case kMCExecValueTypeArrayRef:
		t_success = ctxt.ConvertToArray(p_from_value, *(MCArrayRef *)p_to_value);
		break;
	case kMCExecValueTypeNumberRef:
		t_success = ctxt.ConvertToNumber(p_from_value, *(MCNumberRef *)p_to_value);
		break;
	case kMCExecValueTypeBooleanRef:
		t_success = ctxt.ConvertToBoolean(p_from_value, *(MCBooleanRef *)p_to_value);
		break;
	case kMCExecValueTypeUInt:
		t_success = ctxt.ConvertToUnsignedInteger(p_from_value, *(uinteger_t *)p_to_value);
		break;
	case kMCExecValueTypeInt:
		t_success = ctxt.ConvertToInteger(p_from_value, *(integer_t *)p_to_value);
		break;
	case kMCExecValueTypeBool:
		t_success = ctxt.ConvertToBool(p_from_value, *(bool *)p_to_value);
		break;
	case kMCExecValueTypeDouble:
		t_success = ctxt.ConvertToReal(p_from_value, *(double *)p_to_value);
		break;
	case kMCExecValueTypePoint:
		t_success = ctxt.ConvertToLegacyPoint(p_from_value, *(MCPoint *)p_to_value);
		break;
	case kMCExecValueTypeRectangle:
		t_success = ctxt.ConvertToLegacyRectangle(p_from_value, *(MCRectangle *)p_to_value);
		break;
	case kMCExecValueTypeChar:
		t_success = ctxt.ConvertToChar(p_from_value, *(char_t *)p_to_value);
		break;
	case kMCExecValueTypeColor:
		t_success = ctxt.ConvertToLegacyColor(p_from_value, *(MCColor *)p_to_value);
		break;
	default:
		ctxt.Unimplemented();
		t_success = false;
		break;
	}

	MCValueRelease(p_from_value);
	if (!t_success)
		ctxt.Throw();
}

static void MCExecTypeAssign(MCExecContext &ctxt, MCExecValueType p_from_type, void *p_from_value, void *p_to_value)
{
	switch (p_from_type)
	{
	case kMCExecValueTypeNone:
		*(MCNullRef *)p_to_value = kMCNull;
		break;
	case kMCExecValueTypeValueRef:
		*(MCValueRef *)p_to_value = *(MCValueRef *)p_from_value;
		break;
	case kMCExecValueTypeBooleanRef:
		*(MCBooleanRef *)p_to_value = *(MCBooleanRef *)p_from_value;
		break;
	case kMCExecValueTypeStringRef:
		*(MCStringRef *)p_to_value = *(MCStringRef *)p_from_value;
		break;
	case kMCExecValueTypeNameRef:
		*(MCNameRef *)p_to_value = *(MCNameRef *)p_from_value;
		break;
	case kMCExecValueTypeDataRef:
		*(MCDataRef *)p_to_value = *(MCDataRef *)p_from_value;
		break;
	case kMCExecValueTypeArrayRef:
		*(MCArrayRef *)p_to_value = *(MCArrayRef *)p_from_value;
		break;
	case kMCExecValueTypeNumberRef:
		*(MCNumberRef *)p_to_value = *(MCNumberRef *)p_from_value;
		break;
	case kMCExecValueTypeUInt:
		*(uinteger_t *)p_to_value = *(uinteger_t *)p_from_value;
		break;
	case kMCExecValueTypeInt:
		*(integer_t *)p_to_value = *(integer_t *)p_from_value;
		break;
	case kMCExecValueTypeBool:
		*(bool *)p_to_value = *(bool *)p_from_value;
		break;
	case kMCExecValueTypeDouble:
		*(double *)p_to_value = *(double *)p_from_value;
		break;
	case kMCExecValueTypeFloat:
		*(float *)p_to_value = *(float *)p_from_value;
		break;
	case kMCExecValueTypeChar:
		*(char *)p_to_value = *(char *)p_from_value;
		break;
	case kMCExecValueTypePoint:
		*(MCPoint *)p_to_value = *(MCPoint *)p_from_value;
		break;
	case kMCExecValueTypeColor:
		*(MCColor *)p_to_value = *(MCColor *)p_from_value;
		break;
	case kMCExecValueTypeRectangle:
		*(MCRectangle *)p_to_value = *(MCRectangle *)p_from_value;
		break;
	}
}

void MCExecTypeConvertNumbers(MCExecContext& ctxt, MCExecValueType p_from_type, void *p_from_value, MCExecValueType p_to_type, void *p_to_value)
{
	if (p_from_type == kMCExecValueTypeDouble)
	{
		double t_from = *(double*)p_from_value;

		if (p_to_type == kMCExecValueTypeInt)
			*(integer_t*)p_to_value = (integer_t)(t_from < 0.0 ? t_from - 0.5 : t_from + 0.5);
		else if (p_to_type == kMCExecValueTypeUInt)
			*(uinteger_t*)p_to_value = (uinteger_t)(t_from < 0.0 ? 0 : t_from + 0.5);
		else if (p_to_type == kMCExecValueTypeFloat)
			*(float*)p_to_value = (float)t_from;
		else
			ctxt.Throw();
	}
	else if (p_from_type == kMCExecValueTypeUInt)
	{
		uinteger_t t_from = *(uinteger_t*)p_from_value;

		if (p_to_type == kMCExecValueTypeDouble)
			*(double*)p_to_value = (double)t_from;
		else if (p_to_type == kMCExecValueTypeInt)
			*(integer_t*)p_to_value = (integer_t)t_from;
		else if (p_to_type == kMCExecValueTypeFloat)
			*(float*)p_to_value = (float)t_from;
		else
			ctxt.Throw();
	}
	else if (p_from_type == kMCExecValueTypeInt)
	{
		integer_t t_from = *(integer_t*)p_from_value;

		if (p_to_type == kMCExecValueTypeDouble)
			*(double*)p_to_value = (double)t_from;
		else if (p_to_type == kMCExecValueTypeUInt)
			*(uinteger_t*)p_to_value = (uinteger_t)t_from;
		else if (p_to_type == kMCExecValueTypeFloat)
			*(float*)p_to_value = (float)t_from;
		else
			ctxt.Throw();
	}
	else if (p_from_type == kMCExecValueTypeFloat)
	{
		float t_from = *(float*)p_from_value;

		if (p_to_type == kMCExecValueTypeDouble)
			*(double*)p_to_value = (double)t_from;
		else if (p_to_type == kMCExecValueTypeInt)
			*(integer_t*)p_to_value = (integer_t)(t_from < 0.0 ? t_from - 0.5 : t_from + 0.5);
		else if (p_to_type == kMCExecValueTypeUInt)
			*(uinteger_t*)p_to_value = (uinteger_t)(t_from < 0.0 ? 0 : t_from + 0.5);
		else
			ctxt.Throw();
	}
	else
		ctxt.Throw();
}

void MCExecTypeConvertStringToNumber(MCExecContext &ctxt, MCStringRef p_from, MCExecValueType p_to_type, void *r_to_value)
{
	// Real for the cached-numeric-value fast path (exec.cpp); the
	// parse-it-now path needs ConvertToReal & friends. STUB beyond that.
	double t_real_value;
	if (MCStringGetNumericValue(p_from, t_real_value))
	{
		switch (p_to_type)
		{
		case kMCExecValueTypeDouble:
			*(double*)r_to_value = t_real_value;
			return;
		case kMCExecValueTypeInt:
			*(integer_t*)r_to_value = (integer_t)t_real_value;
			return;
		case kMCExecValueTypeUInt:
			*(uinteger_t*)r_to_value = (uinteger_t)t_real_value;
			return;
		case kMCExecValueTypeFloat:
			*(float*)r_to_value = (float)t_real_value;
			return;
		default:
			break;
		}
	}

	debug("osmo hc stub: MCExecTypeConvertStringToNumber parse path");
	ctxt.Unimplemented();
	ctxt.Throw();
}

void MCExecTypeConvertAndReleaseAlways(MCExecContext& ctxt, MCExecValueType p_from_type, void *p_from_value, MCExecValueType p_to_type, void *p_to_value)
{
	if (p_from_type == p_to_type)
	{
		MCExecTypeAssign(ctxt, p_from_type, p_from_value, p_to_value);
		return;
	}
	else if (MCExecTypeIsNumber(p_to_type))
	{
		if (MCExecTypeIsNumber(p_from_type))
		{
			MCExecTypeConvertNumbers(ctxt, p_from_type, p_from_value, p_to_type, p_to_value);
			return;
		}
		else if (p_from_type == kMCExecValueTypeStringRef)
		{
			MCExecTypeConvertStringToNumber(ctxt, *(MCStringRef*)p_from_value, p_to_type, p_to_value);
			MCValueRelease(*(MCStringRef*)p_from_value);
			return;
		}
		else if (p_from_type == kMCExecValueTypeNameRef)
		{
			MCExecTypeConvertStringToNumber(ctxt, MCNameGetString(*(MCNameRef*)p_from_value), p_to_type, p_to_value);
			MCValueRelease(*(MCNameRef*)p_from_value);
			return;
		}
	}

	MCValueRef t_pivot;
	MCExecTypeConvertToValueRefAndReleaseAlways(ctxt, p_from_type, p_from_value, t_pivot);
	if (ctxt.HasError())
		return;
	MCExecTypeConvertFromValueRefAndReleaseAlways(ctxt, t_pivot, p_to_type, p_to_value);
}

////////////////////////////////////////////////////////////////////////////////

void MCExecTypeRelease(MCExecValue &self)
{
	switch (self.type)
	{
	case kMCExecValueTypeNone:
	case kMCExecValueTypeValueRef:
	case kMCExecValueTypeBooleanRef:
	case kMCExecValueTypeStringRef:
	case kMCExecValueTypeNameRef:
	case kMCExecValueTypeDataRef:
	case kMCExecValueTypeArrayRef:
	case kMCExecValueTypeNumberRef:
		MCValueRelease(self.valueref_value);
		break;
	case kMCExecValueTypeUInt:
	case kMCExecValueTypeInt:
	case kMCExecValueTypeBool:
	case kMCExecValueTypeDouble:
	case kMCExecValueTypeFloat:
	case kMCExecValueTypeChar:
	case kMCExecValueTypePoint:
	case kMCExecValueTypeColor:
	case kMCExecValueTypeRectangle:
		break;
	}
	self.type = kMCExecValueTypeNone;
	self.valueref_value = nil;
}

void MCExecTypeCopy(const MCExecValue &self, MCExecValue &r_dest)
{
	if (MCExecTypeIsValueRef(self.type)
	        || (self.type == kMCExecValueTypeNone && self.valueref_value != nil))
		MCValueCopy(self.valueref_value, r_dest.valueref_value);
	else
		r_dest = self;

	r_dest.type = self.type;
}

void MCExecTypeSetValueRef(MCExecValue &self, MCValueRef p_value)
{
	MCExecValueType t_type;
	switch (MCValueGetTypeCode(p_value))
	{
	case kMCValueTypeCodeArray:
		t_type = kMCExecValueTypeArrayRef;
		break;
	case kMCValueTypeCodeData:
		t_type = kMCExecValueTypeDataRef;
		break;
	case kMCValueTypeCodeString:
		t_type = kMCExecValueTypeStringRef;
		break;
	case kMCValueTypeCodeBoolean:
		t_type = kMCExecValueTypeBooleanRef;
		break;
	case kMCValueTypeCodeNumber:
		t_type = kMCExecValueTypeNumberRef;
		break;
	case kMCValueTypeCodeName:
		t_type = kMCExecValueTypeNameRef;
		break;
	case kMCValueTypeCodeList:
	case kMCValueTypeCodeSet:
		t_type = kMCExecValueTypeValueRef;
		break;
	case kMCValueTypeCodeNull:
		t_type = kMCExecValueTypeNone;
		break;
	default:
		t_type = kMCExecValueTypeValueRef;
		break;
	}
	self.type = t_type;
	self.valueref_value = p_value;
}

bool MCExecTypeIsValueRef(MCExecValueType p_type)
{
	return p_type > kMCExecValueTypeNone && p_type < kMCExecValueTypeUInt;
}

bool MCExecTypeIsNumber(MCExecValueType p_type)
{
	return p_type > kMCExecValueTypeNumberRef && p_type < kMCExecValueTypeChar && p_type != kMCExecValueTypeBool;
}

////////////////////////////////////////////////////////////////////////////////
// MCProperty: STUBS. property.cpp needs the full MCObject graph
// (image/aclip/card/group/field/button/player headers). The tiny
// stage-2 script uses no property expressions; fail loudly.

MCProperty::MCProperty()
{
	tocount = CT_UNDEFINED;
	ptype = CT_UNDEFINED;
	which = P_UNDEFINED;
	function = F_UNDEFINED;
	effective = false;
}

MCProperty::~MCProperty()
{
}

Parse_stat MCProperty::parse(MCScriptPoint &sp, bool the)
{
	// PoC trimmed parse (reference: property.cpp, with its
	// MCNewSyntax/global-property additions and property-info
	// tables left out): an optional "effective", a property name
	// from the factor table, then an optional "of <chunk>" target.
	// Covers the properties Cosmic Osmo scripts set and read
	// (cursor, lockmessages, hilite, icon, loc, ...).
	Symbol_type type;
	const LT *te;

	initpoint(sp);
	if (sp.skip_token(SP_FACTOR, TT_PROPERTY, P_EFFECTIVE) == PS_NORMAL)
		effective = True;
	if (sp.next(type) != PS_NORMAL)
	{
		MCperror->add(PE_PROPERTY_NOPROP, sp);
		return PS_ERROR;
	}
	if (sp.lookup(SP_FACTOR, te) != PS_NORMAL)
	{
		// `the <variable>` reads the variable itself.
		MCVarref *t_var = nullptr;
		if (sp.findvar(sp.gettoken_nameref(), &t_var) == PS_NORMAL)
		{
			destvar = t_var;
			which = P_CUSTOM_VAR;
			return PS_NORMAL;
		}
		MCperror->add(PE_PROPERTY_NOTAPROP, sp);
		return PS_ERROR;
	}
	if (te->type == TT_CLASS && te->which == CT_MARKED)
		which = P_MARKED;
	else if (te->type != TT_PROPERTY)
	{
		MCperror->add(PE_PROPERTY_NOTAPROP, sp);
		return PS_ERROR;
	}
	else
		which = (Properties)te->which;

	// Reference property.cpp modifier handling: "the short id of
	// ..." combines P_SHORT with P_ID into P_SHORT_ID (likewise
	// abbreviate/long, and name/owner). Without this the trimmed
	// parse stopped at "short" and the script failed to parse.
	if (which == P_SHORT || which == P_ABBREVIATE || which == P_LONG)
	{
		if (sp.next(type) == PS_NORMAL && sp.lookup(SP_FACTOR, te) == PS_NORMAL
		        && te->type == TT_PROPERTY
		        && (te->which == P_ID || te->which == P_NAME || te->which == P_OWNER))
			which = (Properties)(te->which + which - P_SHORT + 1);
		else
			sp.backup();
	}

	// PoC count form (reference property.cpp:1257ff, trimmed):
	// `the number of [card|bg] buttons`. The generic chunk parse
	// below rejects the plural class word (TT_CLASS other than
	// marked), which used to lose the whole handler at parse
	// time -- e.g. `repeat with x = 1 to the number of buttons`.
	// On any mismatch, rewind and let the generic parse see it.
	if (which == P_NUMBER)
	{
		MCScriptPoint t_save(sp);
		bool t_count = false;
		if (sp.skip_token(SP_FACTOR, TT_OF) == PS_NORMAL)
		{
			if (sp.next(type) == PS_NORMAL && sp.lookup(SP_FACTOR, te) == PS_NORMAL)
			{
				if (te->type == TT_CHUNK && (te->which == CT_BACKGROUND || te->which == CT_CARD))
				{
					ptype = (Chunk_term)te->which;
					if (sp.next(type) == PS_NORMAL)
						t_count = sp.lookup(SP_FACTOR, te) == PS_NORMAL && te->type == TT_CLASS;
				}
				else if (te->type == TT_CLASS)
					t_count = true;
			}
			if (t_count)
			{
				tocount = (Chunk_term)te->which;
				target = new (nothrow) MCChunk(False);
				return PS_NORMAL;
			}
		}
		sp.restore(t_save);
		ptype = CT_UNDEFINED;
		tocount = CT_UNDEFINED;
	}

	// The reference parses the `of <target>` whenever `of` follows,
	// with or without a leading "the" (property.cpp:1241ff);
	// `the` only gates its custom-variable fallback, omitted in
	// this trimmed parse. Gating on `the` here made
	// `put loc of bg button carrot into X` fail the whole handler
	// parse -- handler invisible, no error, no navigation.
	if (sp.skip_token(SP_FACTOR, TT_OF) == PS_NORMAL)
	{
		target = new (nothrow) MCChunk(False);
		if (target->parse(sp, False) != PS_NORMAL)
		{
			MCperror->add(PE_PROPERTY_NOTAPROP, sp);
			return PS_ERROR;
		}
	}
	return PS_NORMAL;
}

// PoC bridge for button targets (`loc of ...`, `visible of ...`,
// show/hide): classify the target chunk
// the way the hilite bridge in MCProperty::set does, plus button
// names. A bare name (`bg button tape`) evaluates as a string via
// its unqualified-literal variable, a number or variable holding
// one as its digits, and `button id X` is marked CT_ID on the ref.
// Me/the target carry no object ref (function F_ME/F_TARGET);
// `card window` is a card ref with an expression and nothing else.
bool hcResolveButtonTarget(MCExecContext &ctxt, MCChunk *chunk,
                               Director::HcLocTargetKind &kind, Common::String &ref)
{
	ref.clear();
	if (chunk == nullptr)
		return false;
	Functions fn = chunk->getfunction();
	if (fn == F_ME || fn == F_TARGET)
	{
		kind = Director::kHcLocTargetMe;
		return true;
	}
	MCCRef *obj = chunk->getobjectref();
	if (obj != nullptr)
	{
		if (obj->otype != CT_BUTTON || obj->startpos == nullptr)
			return false;
		bool bg = chunk->getbackgroundref() != nullptr || obj->ptype == CT_BACKGROUND;
		MCStringRef t_str = nullptr;
		if (ctxt.EvalExprAsStringRef(obj->startpos, EE_PROPERTY_BADEXPRESSION, t_str))
		{
			const char *t_cstr = t_str != nullptr ? MCStringGetCString(t_str) : nullptr;
			if (t_cstr)
				ref = t_cstr;
		}
		else
			ctxt.IgnoreLastError();
		MCValueRelease(t_str);
		if (ref.empty() && obj->etype != CT_ID)
		{
			// A bare name (`bg button tape`): the reference parses
			// it as an unquoted-literal variable whose value is its
			// own name. The trimmed exec reads such a variable as
			// empty, so fall back to the varref's name -- but only
			// for a genuine UQL, never a variable set to empty.
			MCVarref *t_var = obj->startpos->getrootvarref();
			MCVariable *t_variable = t_var != nullptr ? t_var->getvariable(ctxt) : nullptr;
			if (t_variable != nullptr && t_variable->isuql())
			{
				const char *t_cstr = MCStringGetCString(MCNameGetString(t_variable->getname()));
				if (t_cstr)
					ref = t_cstr;
			}
		}
		if (ref.empty())
			return false;
		// `button id X`: chunk parse records CT_ID in etype (the
		// `id` keyword), not ptype -- ptype holds CT_BACKGROUND
		// for `bg button ...`.
		if (obj->etype == CT_ID)
			kind = bg ? Director::kHcLocTargetBgButtonId : Director::kHcLocTargetCardButtonId;
		else
		{
			bool numeric = true;
			for (uint i = ref[0] == '-' ? 1 : 0; i < ref.size(); ++i)
				if (ref[i] < '0' || ref[i] > '9')
					numeric = false;
			kind = numeric ? (bg ? Director::kHcLocTargetBgButtonNumber : Director::kHcLocTargetCardButtonNumber)
			               : (bg ? Director::kHcLocTargetBgButtonName : Director::kHcLocTargetCardButtonName);
		}
		return true;
	}
	MCCRef *card = chunk->getcardref();
	if (card != nullptr && (card->ptype == CT_STACK || card->etype == CT_EXPRESSION) && chunk->getbackgroundref() == nullptr)
	{
		kind = Director::kHcLocTargetCardWindow;
		return true;
	}
	return false;
}

// PoC: a HyperTalk point string "x,y" (spaces tolerated).
bool hcParsePointString(const Common::String &text, int32_t &x, int32_t &y)
{
	uint comma = text.findFirstOf(',');
	if (comma == Common::String::npos)
		return false;
	x = atoi(text.c_str());
	y = atoi(text.c_str() + comma + 1);
	return true;
}

void MCProperty::eval_ctxt(MCExecContext& ctxt, MCExecValue& r_value)
{
	// PoC: identity properties of "this card" only -- object
	// resolution is stubbed (MCChunk::getoptionalobj), so these
	// are answered from the card id recorded by Director dispatch
	// (MCSetCurrentCardId above), the same way `the clickLoc` is
	// recorded. Per HyperCard semantics the id of a card is its
	// abbreviated form "card id N" and the short id the bare
	// number. P_LONG_ID needs the stack name and still throws, as
	// does every other property (stub contract).
	MCChunk *t_chunk = target.Get();
	MCCRef *t_card = t_chunk != nullptr ? t_chunk->getcardref() : nullptr;
	if ((which == P_SHORT_ID || which == P_ID || which == P_ABBREV_ID)
	        && t_card != nullptr && t_card->etype == CT_THIS
	        && t_chunk->getobjectref() == nullptr
	        && t_chunk->getbackgroundref() == nullptr
	        && MCGetCurrentCardId() != 0)
	{
		int32 t_id = MCGetCurrentCardId();
		if (which == P_SHORT_ID)
		{
			r_value . int_value = t_id;
			r_value . type = kMCExecValueTypeInt;
			return;
		}
		if (!MCStringFormat(r_value . stringref_value, "card id %d", t_id))
		{
			ctxt.Throw();
			return;
		}
		r_value . type = kMCExecValueTypeStringRef;
		return;
	}

	// `the lockScreen` / `the lockmessages` / `the lockrecent`:
	// the sink's booleans, as "true"/"false".
	if (which == P_LOCK_SCREEN || which == P_LOCK_MESSAGES || which == P_LOCK_RECENT) {
		Director::HcActionSink *t_sink = Director::hcGetActionSink();
		bool t_locked = t_sink != nullptr && (which == P_LOCK_SCREEN ? t_sink->screenLocked()
		                                  : which == P_LOCK_MESSAGES ? t_sink->lockMessages()
		                                                           : t_sink->lockRecent());
		if (t_sink != nullptr && MCStringFormat(r_value . stringref_value, "%s", t_locked ? "true" : "false")) {
			r_value . type = kMCExecValueTypeStringRef;
			return;
		}
	}

	// `the number of [card|bg] buttons` (parse in MCProperty::parse):
	// the sink counts the current card/background button list.
	// Other count classes (fields, cards, ...) stay stubbed below.
	if (which == P_NUMBER && tocount == CT_BUTTON)
	{
		Director::HcActionSink *t_sink = Director::hcGetActionSink();
		uint32_t t_count = 0;
		if (t_sink != nullptr && t_sink->getButtonCount(ptype == CT_BACKGROUND, t_count))
		{
			r_value . uint_value = t_count;
			r_value . type = kMCExecValueTypeUInt;
			return;
		}
		debug("osmo hc stub: MCProperty::eval_ctxt number of buttons unresolved");
		ctxt.Throw();
		return;
	}

	// `the loc of <button|me|target|card window>`: the sink resolves
	// the target and answers with its rect centre as "x,y".
	if (which == P_LOCATION)
	{
		Director::HcActionSink *t_sink = Director::hcGetActionSink();
		Director::HcLocTargetKind t_kind;
		Common::String t_ref;
		int32_t t_x = 0, t_y = 0;
		if (t_sink != nullptr
		        && hcResolveButtonTarget(ctxt, target.Get(), t_kind, t_ref)
		        && t_sink->getButtonLoc(t_kind, t_ref, t_x, t_y)
		        && MCStringFormat(r_value . stringref_value, "%d,%d", (int)t_x, (int)t_y))
		{
			r_value . type = kMCExecValueTypeStringRef;
			return;
		}
		debug("osmo hc stub: MCProperty::eval_ctxt loc target not resolved");
		ctxt.Throw();
		return;
	}

	// `the visible of <button|me|target>`: the sink's atts bit, as
	// "true"/"false" (the counterpart of show/hide).
	if (which == P_VISIBLE)
	{
		Director::HcActionSink *t_sink = Director::hcGetActionSink();
		Director::HcLocTargetKind t_kind;
		Common::String t_ref;
		bool t_visible = false;
		if (t_sink != nullptr
		        && hcResolveButtonTarget(ctxt, target.Get(), t_kind, t_ref)
		        && t_sink->getButtonVisible(t_kind, t_ref, t_visible)
		        && MCStringFormat(r_value . stringref_value, "%s", t_visible ? "true" : "false"))
		{
			r_value . type = kMCExecValueTypeStringRef;
			return;
		}
		debug("osmo hc stub: MCProperty::eval_ctxt visible target not resolved");
		ctxt.Throw();
		return;
	}

	debug("osmo hc stub: MCProperty::eval_ctxt property %d", (int)which);
	ctxt.Throw();
}

void MCProperty::set(MCExecContext& ctxt, MCExecValue p_value)
{
	// PoC bridge (hc/hcaction.cpp sink): the properties Cosmic Osmo
	// scripts set -- cursor, lockmessages, lockrecent, lockscreen, hilite.
	// Everything else keeps the stub contract (log + throw, never
	// fake success).
	Director::HcActionSink *t_sink = Director::hcGetActionSink();
	if (t_sink == nullptr || (which != P_CURSOR && which != P_LOCK_MESSAGES && which != P_LOCK_RECENT && which != P_LOCK_SCREEN && which != P_HILITE && which != P_LOCATION && which != P_VISIBLE))
	{
		debug("osmo hc stub: MCProperty::set property %d", (int)which);
		MCExecTypeRelease(p_value);
		ctxt.Throw();
		return;
	}
	MCStringRef t_str = nullptr;
	bool t_ok = ctxt.ConvertToString(p_value.valueref_value, t_str);
	MCExecTypeRelease(p_value);
	if (!t_ok)
		return;
	Common::String t_text;
	if (t_str) {
		const char *t_cstr = MCStringGetCString(t_str);
		if (t_cstr)
			t_text = t_cstr;
		MCValueRelease(t_str);
	}
	switch (which)
	{
	case P_CURSOR:
		t_sink->setCursor(t_text);
		return;
	case P_LOCK_MESSAGES:
		t_sink->setLockMessages(t_text.equalsIgnoreCase("true") || t_text == "1");
		return;
	case P_LOCK_RECENT:
		t_sink->setLockRecent(t_text.equalsIgnoreCase("true") || t_text == "1");
		return;
	case P_LOCK_SCREEN:
		// Reference: true locks, false unlocks (with queued effects;
		// none are queued here, `unlock screen with ...` owns those).
		if (t_text.equalsIgnoreCase("true") || t_text == "1")
			t_sink->lockScreen();
		else
			t_sink->unlockScreen();
		return;
	case P_LOCATION: {
		Director::HcLocTargetKind t_kind;
		Common::String t_ref;
		if (!hcResolveButtonTarget(ctxt, target.Get(), t_kind, t_ref))
		{
			debug("osmo hc set: loc target not resolved");
			ctxt.Throw();
			return;
		}
		// The value is a point string "x,y" (a literal, a variable
		// like xy, or the loc of another button).
		int32_t t_x = 0, t_y = 0;
		if (!hcParsePointString(t_text, t_x, t_y))
		{
			debug("osmo hc set: loc value '%s' is not a point", t_text.c_str());
			ctxt.Throw();
			return;
		}
		if (!t_sink->setButtonLoc(t_kind, t_ref, t_x, t_y))
		{
			debug("osmo hc set: loc target not resolved");
			ctxt.Throw();
		}
		return;
	}
	case P_VISIBLE: {
		Director::HcLocTargetKind t_kind;
		Common::String t_ref;
		if (!hcResolveButtonTarget(ctxt, target.Get(), t_kind, t_ref)
		        || !t_sink->setButtonVisible(t_kind, t_ref, t_text.equalsIgnoreCase("true") || t_text == "1"))
		{
			debug("osmo hc set: visible target not resolved");
			ctxt.Throw();
		}
		return;
	}
	case P_HILITE: {
		Director::HcHiliteTargetKind t_kind = Director::kHcHiliteMe;
		Common::String t_ref;
		MCChunk *t_chunk = target.Get();
		MCCRef *t_obj = t_chunk != nullptr ? t_chunk->getobjectref() : nullptr;
		if (t_obj != nullptr)
		{
			bool t_byId = t_obj->etype == CT_ID; // `id` is etype, not ptype (see hcResolveButtonTarget)
			bool t_bg = t_chunk->getbackgroundref() != nullptr || t_obj->ptype == CT_BACKGROUND;
			t_kind = t_bg ? (t_byId ? Director::kHcHiliteBgButtonId : Director::kHcHiliteBgButtonNumber)
			              : (t_byId ? Director::kHcHiliteCardButtonId : Director::kHcHiliteCardButtonNumber);
			if (t_obj->startpos != nullptr)
			{
				double t_num = 0;
				if (!ctxt.EvalExprAsDouble(t_obj->startpos, EE_PROPERTY_BADEXPRESSION, t_num))
					return;
				t_ref = Common::String::format("%d", (int)t_num);
			}
		}
		if (!t_sink->setHilite(t_kind, t_ref, t_text.equalsIgnoreCase("true") || t_text == "1"))
		{
			debug("osmo hc set: hilite target not resolved");
			ctxt.Throw();
		}
		return;
	}
	default:
		return;
	}
}


////////////////////////////////////////////////////////////////////////////////
// PoC: `the clickLoc` -- the position of the last mouseDown/Up,
// recorded by Director dispatch via MCSetClickLoc. Formatted as
// HyperCard's point string "x,y".
static int32 s_clickLocX = 0;
static int32 s_clickLocY = 0;

void MCSetClickLoc(int32 p_x, int32 p_y)
{
	s_clickLocX = p_x;
	s_clickLocY = p_y;
}

// PoC: current card id for `the short id of this card`, recorded
// by Director dispatch (see MCSetClickLoc above).
static int32 s_currentCardId = 0;

void MCSetCurrentCardId(int32 p_id)
{
	s_currentCardId = p_id;
}

int32 MCGetCurrentCardId(void)
{
	return s_currentCardId;
}


void MCInterfaceEvalClickLoc(MCExecContext& ctxt, MCStringRef& r_string)
{
	Common::String t_loc = Common::String::format("%d,%d", s_clickLocX, s_clickLocY);
	if (!MCStringCreateWithCString(t_loc.c_str(), r_string))
		ctxt.Throw();
}

////////////////////////////////////////////////////////////////////////////////
// PoC: `the mouseclick` and `the mouse is up/down`, backed by the
// wait sink's button state (set on real button events by Director
// dispatch and by the wait pump; a recording fake in tests). The
// reference reads MCscreen->getmouseclick()/getmouse(); the PoC
// has the single Mac button only, so any button number reads it.
// Transplanted MCMouse parse/eval from funcs.cpp (the whole file
// needs the object graph), next to MCInterfaceEvalClickLoc above
// for the same reason.
static bool HCMouseButtonIsDown(void)
{
	Director::HcWaitSink *t_sink = Director::hcGetWaitSink();
	return t_sink && t_sink->mouseButtonDown();
}

void MCInterfaceEvalMouseClick(MCExecContext& ctxt, bool& r_bool)
{
	(void)ctxt;
	r_bool = HCMouseButtonIsDown();
}

void MCInterfaceEvalMouse(MCExecContext& ctxt, integer_t p_which, MCNameRef& r_result)
{
	(void)ctxt;
	(void)p_which;
	r_result = HCMouseButtonIsDown() ? MCN_down : MCN_up;
	MCValueRetain(r_result);
}

MCMouse::~MCMouse()
{
	delete which;
}

Parse_stat MCMouse::parse(MCScriptPoint &sp, bool the)
{
	if (!the)
	{
		if (get0or1param(sp, &which, the) != PS_NORMAL)
		{
			MCperror->add
			(PE_MOUSE_BADPARAM, sp);
			return PS_ERROR;
		}
	}
	else
		initpoint(sp);
	return PS_NORMAL;
}

void MCMouse::eval_ctxt(MCExecContext &ctxt, MCExecValue &r_value)
{
	uinteger_t b;
    if (!ctxt . EvalOptionalExprAsUInt(which, 0, EE_MOUSE_BADSOURCE, b))
        return;

	MCInterfaceEvalMouse(ctxt, b, r_value . nameref_value);
    r_value . type = kMCExecValueTypeNameRef;
}

////////////////////////////////////////////////////////////////////////////////
// MCFunction parse: real implementations transplanted from funcs.cpp
// (which as a whole needs the object graph). Needed for every
// function form, including `the sound` (MCSound) used by play scripts.
Parse_stat MCFunction::parse(MCScriptPoint &sp, bool the)
{
	if (!the)
	{
		if (get0params(sp) != PS_NORMAL)
		{
			MCperror->add(PE_FUNCTION_BADFORM, sp);
			return PS_ERROR;
		}
	}
	else
		initpoint(sp);
	return PS_NORMAL;
}

Parse_stat MCFunction::parsetarget(MCScriptPoint &sp, bool the, bool needone, MCChunk *&object)
{
	initpoint(sp);
	if (sp.skip_token(SP_FACTOR, TT_OF) == PS_NORMAL)
	{
		object = new (nothrow) MCChunk(False);
		if (object->parse(sp, False) != PS_NORMAL)
		{
			MCperror->add(PE_FUNCTION_BADOBJECT, sp);
			return PS_ERROR;
		}
	}
	else if (needone || !the)
	{
		if (sp.skip_token(SP_FACTOR, TT_LPAREN) != PS_NORMAL)
		{
			MCperror->add(PE_FACTOR_NOLPAREN, sp);
			return PS_ERROR;
		}
		if (!needone && sp.skip_token(SP_FACTOR, TT_RPAREN) == PS_NORMAL)
			return PS_NORMAL;
		object = new (nothrow) MCChunk(False);
		if (object->parse(sp, False) != PS_NORMAL)
		{
			MCperror->add(PE_FUNCTION_BADOBJECT, sp);
			return PS_ERROR;
		}
		if (sp.skip_token(SP_FACTOR, TT_RPAREN) != PS_NORMAL)
		{
			MCperror->add(PE_FACTOR_NORPAREN, sp);
			return PS_ERROR;
		}
	}
	return PS_NORMAL;
}

bool MCFunction::params_to_doubles(MCExecContext& ctxt, MCParameter *p_params, real64_t*& r_doubles, uindex_t& r_count)
{
	(void)p_params;
	r_doubles = nullptr;
	r_count = 0;
	debug("osmo hc stub: MCFunction::params_to_doubles");
	ctxt.Throw();
	return false;
}

bool MCMicrosecs::isname(MCScriptPoint &sp)
{
	(void)sp;
	debug("osmo hc stub: MCMicrosecs::isname");
	return false;
}

// Mode hooks (mode.h): no mode-specific commands/functions in the PoC.
MCStatement *MCModeNewCommand(int16 which)
{
	(void)which;
	return nil;
}

MCExpression *MCModeNewFunction(int16 which)
{
	(void)which;
	return nil;
}

MCNameRef MCModeGetEnvironment(void)
{
	static MCNameRef s_environment = nil;
	if (s_environment == nil)
	{
		MCStringRef t_string = nil;
		MCStringCreateWithCString("Macintosh", t_string);
		MCNameCreate(t_string, s_environment);
		MCValueRelease(t_string);
	}
	return MCValueRetain(s_environment);
}

// String->real for numeric literals (scriptpt) and ConvertToNumber
// paths. Real for decimal text; octal conversion delegates to the
// cached numeric value only (MCU_strtor8 is not imported yet).
bool MCTypeConvertStringToReal(MCStringRef p_string, real64_t& r_converted, bool p_convert_octals)
{
	double t_number;
	if (MCStringGetNumericValue(p_string, t_number))
	{
		r_converted = t_number;
		return true;
	}
	if (p_convert_octals)
	{
		debug("osmo hc stub: MCTypeConvertStringToReal octals");
		return false;
	}
	MCAutoStringRefAsCString t_cstring;
	if (!t_cstring.Lock(p_string))
		return false;
	const char *t_str = *t_cstring;
	char *t_end = nullptr;
	double t_value = strtod(t_str, &t_end);
	if (t_end == t_str)
		return false;
	while (*t_end == ' ' || *t_end == '\t')
		t_end++;
	if (*t_end != '\0')
		return false;
	r_converted = t_value;
	return true;
}

MCObject *MCProperty::getobj(MCExecContext &ctxt)
{
	(void)ctxt;
	debug("osmo hc stub: MCProperty::getobj");
	return nil;
}

////////////////////////////////////////////////////////////////////////////////
// Manual additions for stage 2 linking (see linkmap.py output).

bool MCTypeConvertDataToReal(MCDataRef p_data, real64_t& r_converted, bool p_convert_octals)
{
	// Real for decimal data: via a string (upstream uses MCU_strtor8
	// directly on the byte span; octals delegate to the string path).
	MCStringRef t_string = nil;
	if (!MCStringCreateWithNativeChars((const char_t *)MCDataGetBytePtr(p_data), MCDataGetLength(p_data), t_string))
		return false;
	bool t_ok = MCTypeConvertStringToReal(t_string, r_converted, p_convert_octals);
	MCValueRelease(t_string);
	return t_ok;
}

void MCExecParseEnum(MCExecContext& ctxt, MCExecEnumTypeInfo *p_info, MCExecValue p_value, intenum_t& r_value)
{
    MCAutoStringRef t_string;
    MCExecTypeConvertAndReleaseAlways(ctxt, p_value . type, &p_value, kMCExecValueTypeStringRef, &(&t_string));
    if (!ctxt . HasError())
    {
        for(uindex_t i = 0; i < p_info -> count; i++)
            if (!p_info -> elements[i] . read_only &&
                MCStringIsEqualTo(*t_string, MCSTR(p_info -> elements[i] . tag), kMCStringOptionCompareCaseless))
            {
                r_value = p_info -> elements[i] . value;
                return;
            }

        ctxt . LegacyThrow(EE_PROPERTY_BADENUMVALUE);
    }
}

regexp *MCR_compile(MCStringRef exp, bool casesensitive)
{
	(void)exp;
	(void)casesensitive;
	// PoC stub: regex (PCRE) is not imported; pattern matching fails loudly.
	debug("osmo hc stub: MCR_compile");
	return nullptr;
}

const MCDateTimeLocale *MCS_getdatetimelocale(void)
{
	// PoC: no locale object; date code treats nil as the basic locale.
	return nil;
}

bool lookup_property_override(const LT& p_token, Properties& r_property)
{
	(void)p_token;
	(void)r_property;
	// PoC: no property overrides without the object graph.
	return false;
}

MCChunkOffset::~MCChunkOffset()
{
	delete part;
	delete whole;
	delete offset;
}

Parse_stat MCChunkOffset::parse(MCScriptPoint &sp, bool the)
{
	if (get2or3params(sp, &part, &whole, &offset) != PS_NORMAL)
	{
		MCperror->add(PE_OFFSET_BADPARAMS, sp);
		return PS_ERROR;
	}
	return PS_NORMAL;
}

void MCChunkOffset::eval_ctxt(MCExecContext &ctxt, MCExecValue &r_value)
{
    uinteger_t t_start;
    if (!ctxt . EvalOptionalExprAsUInt(offset, 0, EE_OFFSET_BADOFFSET, t_start))
        return;

    if (delimiter == CT_BYTE)
    {
        MCAutoDataRef t_chunk;
        if (!ctxt . EvalExprAsDataRef(part, EE_OFFSET_BADPART, &t_chunk))
            return;
        
        MCAutoDataRef t_string;
        if (!ctxt . EvalExprAsDataRef(whole, EE_OFFSET_BADWHOLE, &t_string))
            return;
        
        MCStringsEvalByteOffset(ctxt, *t_chunk, *t_string, t_start, r_value . uint_value);
        r_value . type = kMCExecValueTypeUInt;
        return;
    }
    
    MCAutoStringRef t_chunk;
    if (!ctxt . EvalExprAsStringRef(part, EE_OFFSET_BADPART, &t_chunk))
        return;
    
    MCAutoStringRef t_string;
    if (!ctxt . EvalExprAsStringRef(whole, EE_OFFSET_BADWHOLE, &t_string))
        return;
    
	switch (delimiter)
	{
	case CT_ITEM:
		MCStringsEvalItemOffset(ctxt, *t_chunk, *t_string, t_start, r_value . uint_value);
		break;
	case CT_LINE:
		MCStringsEvalLineOffset(ctxt, *t_chunk, *t_string, t_start, r_value . uint_value);
		break;
	case CT_WORD:
		MCStringsEvalWordOffset(ctxt, *t_chunk, *t_string, t_start, r_value . uint_value);
		break;
    case CT_TOKEN:
        MCStringsEvalTokenOffset(ctxt, *t_chunk, *t_string, t_start, r_value . uint_value);
        break;
	case CT_CHARACTER:
		MCStringsEvalOffset(ctxt, *t_chunk, *t_string, t_start, r_value . uint_value);
		break;
    case CT_PARAGRAPH:
        MCStringsEvalParagraphOffset(ctxt, *t_chunk, *t_string, t_start, r_value . uint_value);
        break;
    case CT_SENTENCE:
        MCStringsEvalSentenceOffset(ctxt, *t_chunk, *t_string, t_start, r_value . uint_value);
        break;
    case CT_TRUEWORD:
        MCStringsEvalTrueWordOffset(ctxt, *t_chunk, *t_string, t_start, r_value . uint_value);
        break;
    case CT_CODEPOINT:
        MCStringsEvalCodepointOffset(ctxt, *t_chunk, *t_string, t_start, r_value . uint_value);
        break;
    case CT_CODEUNIT:
        MCStringsEvalCodeunitOffset(ctxt, *t_chunk, *t_string, t_start, r_value . uint_value);
        break;
	default:
		MCUnreachable();
		break;
	}
    
    r_value . type = kMCExecValueTypeUInt;
}


bool MCParamFunction::params_to_doubles(MCExecContext& ctxt, double*& r_doubles, uinteger_t& r_count)
{
	r_doubles = nullptr;
	r_count = 0;
	debug("osmo hc stub: MCParamFunction::params_to_doubles");
	ctxt.Throw();
	return false;
}

////////////////////////////////////////////////////////////////////////////////
// MCObject methods referenced by chunk/parentscript/exec-engine.
// STUBS: the real object graph arrives with the hcnb lite classes.

void MCObject::eval(MCExecContext& ctxt, MCStringRef p_script, MCValueRef& r_value)
{
	(void)p_script;
	(void)r_value;
	debug("osmo hc stub: MCObject::eval");
	ctxt.Throw();
}

MCHandler *MCObject::findhandler(Handler_type p_type, MCNameRef name)
{
	(void)p_type;
	(void)name;
	debug("osmo hc stub: MCObject::findhandler");
	return nil;
}

MCParentScript *MCObject::getparentscript(void) const
{
	debug("osmo hc stub: MCObject::getparentscript");
	return nil;
}

bool MCObject::names(Properties which, MCValueRef& r_name)
{
	(void)which;
	(void)r_name;
	debug("osmo hc stub: MCObject::names");
	return false;
}

void MCObject::signallisteners(Properties which)
{
	(void)which;
	debug("osmo hc stub: MCObject::signallisteners");
}
