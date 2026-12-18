#pragma once

#include <Core/Names.h>
#include <Core/Types.h>
#include <Parsers/IAST_fwd.h>

#include <optional>

namespace DB
{

class ASTQueryParameter;
class ASTSetQuery;
class Field;
class SettingsChanges;
struct Settings;
enum class QueryParameterKind : uint8_t;

/// Parser limits for the values of `Expression` and `ExpressionList` parameters.
struct QueryParameterParserLimits
{
    size_t max_query_size = 0;
    size_t max_parser_depth = 0;
    size_t max_parser_backtracks = 0;

    static QueryParameterParserLimits fromSettings(const Settings & settings);
};

/// Visit substitutions in a query, replace ASTQueryParameter with ASTLiteral.
/// Replace `Expression` and `ExpressionList` parameters with the parsed AST of their values;
/// the elements of an `ExpressionList` value are spliced into the list the parameter is an element of,
/// but among function arguments only into `(...)` and `[...]`.
/// Rebuild ASTIdentifiers if some parts are ASTQueryParameter.
class ReplaceQueryParameterVisitor
{
public:
    /// Without `parser_limits`, a parameter of kind `Expression` or `ExpressionList` is refused;
    /// the call of a parameterized view passes none.
    explicit ReplaceQueryParameterVisitor(
        const NameToNameMap & parameters, std::optional<QueryParameterParserLimits> parser_limits_ = {})
        : query_parameters(parameters)
        , parser_limits(parser_limits_)
    {}

    void visit(ASTPtr & ast);

    /// Resolve query parameters used as setting values (e.g. `max_threads = {threads:UInt64}`)
    /// directly in a SettingsChanges list. Used when settings from a query are applied to a
    /// context outside of the full AST traversal (e.g. on the client side).
    void visitSettingsChanges(SettingsChanges & changes);

    [[nodiscard]] size_t getNumberOfReplacedParameters() const { return num_replaced_parameters; }

private:
    const NameToNameMap & query_parameters;
    std::optional<QueryParameterParserLimits> parser_limits;
    size_t num_replaced_parameters = 0;

    const String & getParamValue(const String & name);
    void resolveParameterizedAlias(ASTPtr & ast);
    void visitIdentifier(ASTPtr & ast);
    /// `in_select_list`: the parameter is a direct element of the select list or `WITH` list of a `SELECT`, so its value
    /// may have its own top-level alias or be a column matcher such as `*`.
    void visit(ASTPtr & ast, bool in_select_list);
    void visitChild(IAST & parent, ASTPtr & child, bool in_select_list = false);
    void visitQueryParameter(ASTPtr & ast, bool in_select_list);
    void visitExpressionParameter(ASTPtr & ast, QueryParameterKind kind, bool in_select_list);
    ASTPtr parseParameterValue(const ASTQueryParameter & param, QueryParameterKind kind);
    void visitSetQuery(ASTSetQuery & set_query);
    void visitChildren(ASTPtr & ast);
    void visitListElements(ASTPtr & list, bool flatten, bool in_select_list);

    /// Resolve a query parameter (name + declared type) into a concrete Field value.
    /// Shared by visitQueryParameter (which wraps it into an AST literal) and visitSettingsChanges
    /// (which stores it directly as a setting value).
    Field resolveParameterValueAsField(const String & name, const String & type_name);
};

/// Resolve query parameters used as setting values in a SettingsChanges list, in place.
/// Convenience wrapper around ReplaceQueryParameterVisitor::visitSettingsChanges.
void replaceQueryParametersInSettingsChanges(SettingsChanges & changes, const NameToNameMap & parameters);

}
