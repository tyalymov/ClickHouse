#include <Columns/IColumn.h>
#include <Core/Settings.h>
#include <DataTypes/DataTypeCustomSimpleAggregateFunction.h>
#include <DataTypes/DataTypeFactory.h>
#include <DataTypes/DataTypeString.h>
#include <DataTypes/DataTypesDecimal.h>
#include <DataTypes/IDataType.h>
#include <DataTypes/TypeTree.h>
#include <Formats/FormatSettings.h>
#include <IO/ReadBufferFromString.h>
#include <Interpreters/IdentifierSemantic.h>
#include <Interpreters/ReplaceQueryParameterVisitor.h>
#include <Interpreters/addTypeConversionToAST.h>
#include <Parsers/ASTCreateQuery.h>
#include <Parsers/ASTCreateHandlerQuery.h>
#include <Parsers/ASTDictionaryAttributeDeclaration.h>
#include <Parsers/ASTExpressionList.h>
#include <Parsers/ASTFunction.h>
#include <Parsers/ASTIdentifier.h>
#include <Parsers/ASTInsertQuery.h>
#include <Parsers/ASTLiteral.h>
#include <Parsers/ASTOrderByElement.h>
#include <Parsers/ASTPartition.h>
#include <Parsers/ASTQueryParameter.h>
#include <Parsers/ASTQueryWithOutput.h>
#include <Parsers/ASTSelectIntersectExceptQuery.h>
#include <Parsers/ASTSelectQuery.h>
#include <Parsers/ASTSelectWithUnionQuery.h>
#include <Parsers/ASTSetQuery.h>
#include <Parsers/ASTViewTargets.h>
#include <Parsers/ExpressionListParsers.h>
#include <Parsers/FieldFromAST.h>
#include <Parsers/TablePropertiesQueriesASTs.h>
#include <Parsers/parseQuery.h>
#include <Analyzer/Utils.h>
#include <Common/SettingsChanges.h>
#include <Common/StringUtils.h>
#include <Common/checkStackSize.h>
#include <Common/quoteString.h>
#include <Common/typeid_cast.h>


namespace DB
{

namespace Setting
{
    extern const SettingsUInt64 max_query_size;
    extern const SettingsUInt64 max_parser_depth;
    extern const SettingsUInt64 max_parser_backtracks;
}

namespace ErrorCodes
{
    extern const int UNKNOWN_QUERY_PARAMETER;
    extern const int BAD_QUERY_PARAMETER;
    extern const int LOGICAL_ERROR;
}

/// `Expression` and `ExpressionList` are not data types: the value is SQL text.
enum class QueryParameterKind : uint8_t
{
    Typed,
    Expression,
    ExpressionList,
};

namespace
{
QueryParameterKind getParameterKind(std::string_view type);
}

QueryParameterParserLimits QueryParameterParserLimits::fromSettings(const Settings & settings)
{
    return {settings[Setting::max_query_size], settings[Setting::max_parser_depth], settings[Setting::max_parser_backtracks]};
}

/// It is important to keep in mind that in the case of ASTIdentifier, we are changing the shared object itself,
/// and all shared_ptr's that pointed to the original object will now point to the new replaced value.
/// However, with ASTQueryParameter, we are only assigning a new value to the passed shared_ptr, while
/// all other shared_ptr's still point to the old ASTQueryParameter.

void ReplaceQueryParameterVisitor::visit(ASTPtr & ast)
{
    visit(ast, /*in_select_list=*/ false);
}

void ReplaceQueryParameterVisitor::visit(ASTPtr & ast, bool in_select_list)
{
    checkStackSize();
    resolveParameterizedAlias(ast);

    if (ast->as<ASTQueryParameter>())
        visitQueryParameter(ast, in_select_list);
    else if (ast->as<ASTIdentifier>() || ast->as<ASTTableIdentifier>())
        visitIdentifier(ast);
    else if (auto * set_query = ast->as<ASTSetQuery>())
        visitSetQuery(*set_query);
    else if (const auto settings_clauses = [&]
             {
                 /// The query-level `SETTINGS` clauses of this node, in the order they are applied.
                 std::vector<const ASTSetQuery *> clauses;
                 auto add_clause = [&](const ASTPtr & settings_ast)
                 {
                     if (const auto * clause = settings_ast ? settings_ast->as<ASTSetQuery>() : nullptr;
                         clause && !clause->query_parameters.empty())
                         clauses.push_back(clause);
                 };

                 if (const auto * select_query = ast->as<ASTSelectQuery>())
                 {
                     add_clause(select_query->settings());
                     return clauses;
                 }

                 /// `INSERT ... SETTINGS param_x = ...` binds `x` for the whole statement, also for `PARTITION BY`.
                 if (const auto * insert_query = ast->as<ASTInsertQuery>())
                 {
                     add_clause(insert_query->settings_ast);
                     return clauses;
                 }

                 if (const auto * query_with_output = dynamic_cast<const ASTQueryWithOutput *>(ast.get()))
                     add_clause(query_with_output->settings_ast);

                 /// A trailing `SETTINGS` clause of a set operation is query-level - it applies to every
                 /// operand - but the grammar leaves it on the LAST operand, possibly nested into
                 /// `INTERSECT` / `EXCEPT` nodes (`ASTQueryWithOutput::settings_ast` is filled only for the
                 /// top-level query, after `FORMAT`). Scope its `param_*` bindings over every operand, after
                 /// the ones of `settings_ast`, in the same order as `QueryTreeBuilder` applies both clauses
                 /// to the whole union; otherwise a placeholder in another operand would be substituted
                 /// with a different value or reported as an unknown query parameter.
                 if (const auto * select_with_union = ast->as<ASTSelectWithUnionQuery>();
                     select_with_union && select_with_union->list_of_selects && !select_with_union->list_of_selects->children.empty())
                     add_clause(ASTSelectIntersectExceptQuery::getTrailingSettings(select_with_union->list_of_selects->children.back()));
                 else if (const auto * intersect_except = ast->as<ASTSelectIntersectExceptQuery>(); intersect_except && !intersect_except->children.empty())
                     add_clause(ASTSelectIntersectExceptQuery::getTrailingSettings(intersect_except->children.back()));

                 return clauses;
             }();
             !settings_clauses.empty())
    {
        NameToNameMap scoped_parameters = query_parameters;
        for (const auto * settings : settings_clauses)
            for (const auto & [name, value] : settings->query_parameters)
                scoped_parameters.insert_or_assign(name, value);

        ReplaceQueryParameterVisitor scoped_visitor(scoped_parameters, parser_limits);
        scoped_visitor.visitChildren(ast);
        num_replaced_parameters += scoped_visitor.getNumberOfReplacedParameters();
    }
    else
    {
        if (auto * describe_query = dynamic_cast<ASTDescribeQuery *>(ast.get()); describe_query && describe_query->table_expression)
            visitChildren(describe_query->table_expression);
        else if (dynamic_cast<ASTCreateHandlerQuery *>(ast.get()))
        {
            /// The handler's query (the AS clause) is the parameterizable interface of the handler;
            /// its placeholders are substituted at handler-invocation time and must be preserved at
            /// create/alter time. There is nothing else in the statement that needs substitution.
        }
        else if (auto * create_query = dynamic_cast<ASTCreateQuery *>(ast.get()))
        {
            if (create_query->isParameterizedView())
            {
                /// For a parameterized view the SELECT body contains query parameters that
                /// form the view's parameterizable interface; they are substituted at
                /// view-call time and must be preserved here. Other parts of the query
                /// (database name, table name, columns list, storage, view targets) are
                /// still subject to parameter substitution at create time.
                const IAST * select_node = create_query->select;
                for (auto & child : create_query->children)
                {
                    if (child.get() != select_node)
                        visitChild(*create_query, child);
                }
            }
            else if (create_query->targets && create_query->targets->hasTableASTWithQueryParams(ViewTarget::To))
            {
                auto to_table_ast = create_query->targets->getTableASTWithQueryParams(ViewTarget::To);

                visit(to_table_ast);

                create_query->targets->setTableID(ViewTarget::To, to_table_ast->as<ASTTableIdentifier>()->getTableId());
                create_query->targets->setTableASTWithQueryParams(ViewTarget::To, nullptr);

                visitChildren(ast);
            }
            else
                visitChildren(ast);
        }
        else if (auto * attribute = ast->as<ASTDictionaryAttributeDeclaration>();
                 attribute && attribute->expression && attribute->expression->as<ASTQueryParameter>()
                 /// The value of an `Expression` parameter is the expression itself, even when it is a literal.
                 && getParameterKind(attribute->expression->as<ASTQueryParameter &>().type) == QueryParameterKind::Typed)
        {
            const String type_name = attribute->expression->as<ASTQueryParameter &>().type;
            visitChildren(ast);
            /// A string literal at the root of `EXPRESSION` is the text of the expression, so a parameter there stays a value.
            if (attribute->expression->as<ASTLiteral>())
                attribute->replace(attribute->expression, addTypeConversionToAST(ASTPtr(attribute->expression), type_name));
        }
        else if (auto * partition = ast->as<ASTPartition>())
        {
            visitChildren(ast);

            /// `ParserPartition` counted the elements of the tuple before an `ExpressionList` was spliced into it.
            if (const auto * tuple = partition->value ? partition->value->as<ASTFunction>() : nullptr; tuple && tuple->name == "tuple")
                partition->fields_count = tuple->arguments ? tuple->arguments->children.size() : 0;
        }
        else
            visitChildren(ast);
    }
}


void ReplaceQueryParameterVisitor::visitChildren(ASTPtr & ast)
{
    if (ast->as<ASTExpressionList>())
    {
        visitListElements(ast, /*flatten=*/ true, /*in_select_list=*/ false);
        return;
    }

    const auto * function = ast->as<ASTFunction>();
    const auto * select_query = ast->as<ASTSelectQuery>();

    for (auto & child : ast->children)
    {
        if (function && (child == function->arguments || child == function->parameters))
        {
            /// The AST does not tell a call from special syntax (`CASE`, `CAST(x AS T)`, ...),
            /// so a list parameter is one argument everywhere but in `(...)` and `[...]`.
            const bool flatten = child == function->arguments && function->isOperator()
                && (function->name == "tuple" || function->name == "array");
            visitListElements(child, flatten, /*in_select_list=*/ false);
        }
        else if (select_query && (child == select_query->select() || child == select_query->with()))
            visitListElements(child, /*flatten=*/ true, /*in_select_list=*/ true);
        else
            visitChild(*ast, child);
    }
}

void ReplaceQueryParameterVisitor::visitChild(IAST & parent, ASTPtr & child, bool in_select_list)
{
    IAST * old_ptr = child.get();
    visit(child, in_select_list);

    /// Some AST classes have naked pointers to children elements as members.
    /// We have to replace them if the child was replaced.
    if (child.get() != old_ptr)
        parent.updatePointerToChild(old_ptr, child);
}

const String & ReplaceQueryParameterVisitor::getParamValue(const String & name)
{
    auto search = query_parameters.find(name);
    if (search == query_parameters.end())
        throw Exception(ErrorCodes::UNKNOWN_QUERY_PARAMETER, "Substitution {} is not set", backQuote(name));

    ++num_replaced_parameters;
    return search->second;
}

namespace
{

QueryParameterKind getParameterKind(std::string_view type)
{
    while (!type.empty() && isWhitespaceASCII(type.back()))
        type.remove_suffix(1);
    if (type == "Expression")
        return QueryParameterKind::Expression;
    if (type == "ExpressionList")
        return QueryParameterKind::ExpressionList;
    return QueryParameterKind::Typed;
}

std::string_view getKindName(QueryParameterKind kind)
{
    switch (kind)
    {
        case QueryParameterKind::Expression:
            return "Expression";
        case QueryParameterKind::ExpressionList:
            return "ExpressionList";
        case QueryParameterKind::Typed:
            break;
    }
    throw Exception(ErrorCodes::LOGICAL_ERROR, "A typed query parameter has no kind name");
}

/// Outside a select list the grammar may have no alias (a projection `ORDER BY`, a mutation `WHERE`) and no column matcher
/// (`VALUES`, a column `DEFAULT`), and the formatted query must parse back to the same tree.
void checkValueFitsPosition(const IAST & value, const String & name, QueryParameterKind kind, bool in_select_list)
{
    if (in_select_list)
        return;
    if (!dynamic_cast<const ASTWithAlias *>(&value))
        throw Exception(ErrorCodes::BAD_QUERY_PARAMETER,
            "The value of query parameter {} of kind {} cannot be a column matcher such as `*` in this position", backQuote(name), getKindName(kind));
    if (!value.tryGetAlias().empty())
        throw Exception(ErrorCodes::BAD_QUERY_PARAMETER,
            "The value of query parameter {} of kind {} cannot have an alias in this position", backQuote(name), getKindName(kind));
}

/// A parameter of kind `ExpressionList` that is replaced by the elements of its value
/// when it stands as an element of a list: no alias and no parentheses.
const ASTQueryParameter * getSplicedParameter(const ASTPtr & element)
{
    const auto * param = element->as<ASTQueryParameter>();
    if (param && getParameterKind(param->type) == QueryParameterKind::ExpressionList
        && param->alias.empty() && !param->parametrised_alias && !param->isParenthesized())
        return param;
    return nullptr;
}

/// The first query parameter in a parsed value, or nullptr.
const ASTQueryParameter * findQueryParameter(const IAST & ast)
{
    checkStackSize();

    if (const auto * param = ast.as<ASTQueryParameter>())
        return param;

    /// An alias parameter is not among the children.
    if (const auto * with_alias = dynamic_cast<const ASTWithAlias *>(&ast); with_alias && with_alias->parametrised_alias)
        return with_alias->parametrised_alias.get();

    if (const auto * set_query = ast.as<ASTSetQuery>())
    {
        for (const auto & change : set_query->changes)
        {
            CustomType custom;
            if (change.value.tryGet<CustomType>(custom) && std::string_view(custom.getTypeName()) == FieldFromASTImpl::name)
                if (const auto * param = findQueryParameter(*dynamic_cast<const FieldFromASTImpl &>(custom.getImpl()).ast))
                    return param;
        }
    }

    for (const auto & child : ast.children)
        if (const auto * param = findQueryParameter(*child))
            return param;

    return nullptr;
}

/// Return true if we cannot use cast from Field for this type and need to use cast from String
bool needCastFromString(const DataTypePtr & type)
{
    if (type->getCustomSerialization())
        return true;

    return anyInTypeTree(*type, [](const IDataType & t) { return isVariant(t) || isDynamic(t) || isObject(t); });
}

/// Return true if the text of a `Field` of this type is not cast back from `String` to the same value:
/// a `DateTime64` / `Time64` value is printed as a decimal, which a cast from `String` parses as date-time text.
bool needExactLiteral(const DataTypePtr & type)
{
    return !needCastFromString(type) && anyInTypeTree(*type, [](const IDataType & t) { return isDateTime64(t) || isTime64(t); });
}

/// Build an AST literal for a query parameter, optionally wrapping it in a CAST.
/// String literals don't need CAST to support substitutions in simple queries
/// that don't support expressions (such as CREATE USER).
ASTPtr makeASTForQueryParameter(const Field & literal, const String & type_name, const DataTypePtr & data_type)
{
    if (typeid_cast<const DataTypeString *>(data_type.get()))
        return make_intrusive<ASTLiteral>(literal);
    if (needExactLiteral(data_type))
    {
        /// The printed decimal of each `DateTime64` / `Time64` is cast back exactly through `Decimal128` of the same scale.
        auto carrier_type = rewriteTypeTree(
            data_type,
            [](const DataTypePtr & type) -> DataTypePtr
            {
                if (isDateTime64(type) || isTime64(type))
                    return make_intrusive<DataTypeDecimal<Decimal128>>(static_cast<UInt32>(DecimalUtils::max_precision<Decimal128>), getDecimalScale(*type));
                /// Parsing the name checks the aggregate function's argument types, which may reject the decimals,
                /// e.g. `SimpleAggregateFunction(timeSeriesGroupArray, ...)`.
                if (typeid_cast<const DataTypeCustomSimpleAggregateFunction *>(type->getCustomName()))
                    return type->cloneWithChildren(type->getChildren());
                return type;
            },
            CustomizationPolicy::Refuse);
        if (carrier_type)
            return addTypeConversionToAST(addTypeConversionToAST(make_intrusive<ASTLiteral>(literal), carrier_type->getName()), type_name);
    }
    return addTypeConversionToAST(make_intrusive<ASTLiteral>(literal), type_name);
}

}

Field ReplaceQueryParameterVisitor::resolveParameterValueAsField(const String & name, const String & type_name)
{
    const auto data_type = DataTypeFactory::instance().get(type_name);

    auto it = query_parameters.find(name);
    if (it == query_parameters.end())
    {
        /// If a parameter has Nullable type and is not specified, assume its value is NULL.
        if (!isNullableOrLowCardinalityNullable(data_type))
            throw Exception(ErrorCodes::UNKNOWN_QUERY_PARAMETER, "Substitution {} is not set", backQuote(name));

        ++num_replaced_parameters;
        return Field();
    }

    const String & value = it->second;

    auto temp_column_ptr = data_type->createColumn();
    IColumn & temp_column = *temp_column_ptr;
    ReadBufferFromString read_buffer{value};
    FormatSettings format_settings;

    const SerializationPtr & serialization = data_type->getDefaultSerialization();
    try
    {
        /// The messages of the parser, recorded in `system.errors`, may contain the value.
        Exception::SuppressErrorCodesScope suppress_error_codes;
        if (name == "_request_body")
            serialization->deserializeWholeText(temp_column, read_buffer, format_settings);
        else
            serialization->deserializeTextEscaped(temp_column, read_buffer, format_settings);
    }
    catch (const Exception & e)
    {
        /// The parser's message may contain the value, which may be secret (e.g. a key of `encrypt`).
        throw Exception(e.code(), "Cannot parse query parameter {{{}:{}}}", name, type_name);
    }

    if (!read_buffer.eof())
        throw Exception(ErrorCodes::BAD_QUERY_PARAMETER,
            "Cannot parse query parameter {{{}:{}}} completely: only {} of {} bytes were parsed",
            name, type_name, read_buffer.count(), value.size());

    Field literal;

    /// For some data types we should use CAST from String,
    /// because CAST from field may not work correctly (for example for type IPv6, JSON, Dynamic, etc).
    if (needCastFromString(data_type))
    {
        WriteBufferFromOwnString value_buf;
        serialization->serializeText(temp_column, 0, value_buf, format_settings);
        literal = value_buf.str();
    }
    else
    {
        literal = temp_column[0];
    }

    ++num_replaced_parameters;
    return literal;
}

void ReplaceQueryParameterVisitor::visitQueryParameter(ASTPtr & ast, bool in_select_list)
{
    const auto & ast_param = ast->as<ASTQueryParameter &>();
    const String & type_name = ast_param.type;
    String alias = ast_param.alias;

    if (const auto kind = getParameterKind(type_name); kind != QueryParameterKind::Typed)
    {
        visitExpressionParameter(ast, kind, in_select_list);
        return;
    }

    const auto data_type = DataTypeFactory::instance().get(type_name);
    Field literal = resolveParameterValueAsField(ast_param.name, type_name);

    ast = makeASTForQueryParameter(literal, type_name, data_type);

    /// Keep the original alias.
    ast->setAlias(alias);
}

ASTPtr ReplaceQueryParameterVisitor::parseParameterValue(const ASTQueryParameter & param, QueryParameterKind kind)
{
    const auto kind_name = getKindName(kind);

    if (!parser_limits)
        throw Exception(ErrorCodes::BAD_QUERY_PARAMETER,
            "Query parameter {} of kind {} cannot be substituted here", backQuote(param.name), kind_name);

    const String & value = getParamValue(param.name);
    auto parse = [&](IParser && parser)
    {
        return parseQuery(parser, value.data(), value.data() + value.size(),
            fmt::format("value of query parameter {} of kind {}", backQuote(param.name), kind_name),
            parser_limits->max_query_size, parser_limits->max_parser_depth, parser_limits->max_parser_backtracks);
    };
    auto parsed = kind == QueryParameterKind::Expression
        ? parse(ParserExpressionWithOptionalAlias(/*allow_alias_without_as_keyword=*/ false))
        : parse(ParserNotEmptyExpressionList(/*allow_alias_without_as_keyword=*/ false));

    if (const auto * nested = findQueryParameter(*parsed))
        throw Exception(ErrorCodes::BAD_QUERY_PARAMETER,
            "The value of query parameter {} of kind {} contains query parameter {}; "
            "parameters are not substituted inside such values",
            backQuote(param.name), kind_name, backQuote(nested->name));

    return parsed;
}

void ReplaceQueryParameterVisitor::visitExpressionParameter(ASTPtr & ast, QueryParameterKind kind, bool in_select_list)
{
    const auto & param = ast->as<ASTQueryParameter &>();
    const String name = param.name;
    const String alias = param.alias;
    const bool is_parenthesized = param.isParenthesized();
    const auto kind_name = getKindName(kind);

    ASTPtr value = parseParameterValue(param, kind);

    if (auto * list = value->as<ASTExpressionList>())
    {
        if (list->children.size() == 1)
            value = list->children.front();
        else if (is_parenthesized)
            value = makeASTOperator("tuple", std::move(list->children));
        else
            throw Exception(ErrorCodes::BAD_QUERY_PARAMETER,
                "Query parameter {} of kind {} has {} elements, but it is used where one expression is expected",
                backQuote(name), kind_name, list->children.size());
    }

    /// An alias of the parameter replaces the alias of the value.
    if (!alias.empty())
    {
        if (!dynamic_cast<const ASTWithAlias *>(value.get()))
            throw Exception(ErrorCodes::BAD_QUERY_PARAMETER,
                "The value of query parameter {} of kind {} cannot have an alias", backQuote(name), kind_name);
        value->setAlias(alias);
    }
    else
        checkValueFitsPosition(*value, name, kind, in_select_list);

    ast = std::move(value);
}

void ReplaceQueryParameterVisitor::visitListElements(ASTPtr & list, bool flatten, bool in_select_list)
{
    auto & elements = list->children;
    for (size_t i = 0; i < elements.size();)
    {
        const ASTQueryParameter * param = nullptr;
        ASTOrderByElement * order_element = elements[i]->as<ASTOrderByElement>();
        if (flatten)
            param = order_element && !order_element->children.empty() ? getSplicedParameter(order_element->children.front())
                                                                      : getSplicedParameter(elements[i]);

        if (!param)
        {
            visitChild(*list, elements[i], in_select_list);
            ++i;
            continue;
        }

        /// The other children of an `ORDER BY` element (for example `WITH FILL`) are visited before it is copied.
        if (order_element)
        {
            for (size_t j = 1; j < order_element->children.size(); ++j)
                visitChild(*order_element, order_element->children[j]);
        }

        ASTPtr parsed = parseParameterValue(*param, QueryParameterKind::ExpressionList);
        ASTs values = std::move(parsed->as<ASTExpressionList &>().children);
        ASTs replacement;
        replacement.reserve(values.size());
        for (auto & value : values)
        {
            checkValueFitsPosition(*value, param->name, QueryParameterKind::ExpressionList, in_select_list);
            if (!order_element)
            {
                replacement.push_back(std::move(value));
                continue;
            }
            auto copy = order_element->clone();
            copy->children.front() = std::move(value);
            replacement.push_back(std::move(copy));
        }

        /// The spliced values contain no parameters, so they are not visited.
        const size_t count = replacement.size();
        elements.erase(elements.begin() + i);
        elements.insert(elements.begin() + i, std::make_move_iterator(replacement.begin()), std::make_move_iterator(replacement.end()));
        i += count;
    }
}

void ReplaceQueryParameterVisitor::visitSettingsChanges(SettingsChanges & changes)
{
    /// A setting value can be a query parameter, e.g. `SET max_threads = {threads:UInt64}`
    /// or `SELECT ... SETTINGS max_threads = {threads:UInt64}`. The parser stores such a value
    /// as an ASTQueryParameter wrapped into a Field (see ParserSetQuery); resolve it into the
    /// concrete value here, before the settings are applied.
    for (auto & change : changes)
    {
        CustomType custom;
        if (!change.value.tryGet<CustomType>(custom) || std::string_view(custom.getTypeName()) != FieldFromASTImpl::name)
            continue;

        const auto & ast = dynamic_cast<const FieldFromASTImpl &>(custom.getImpl()).ast;
        const auto * param = ast->as<ASTQueryParameter>();
        if (!param)
            continue; /// Some other AST-valued setting, e.g. `disk = disk(...)`; leave it untouched.

        if (const auto kind = getParameterKind(param->type); kind != QueryParameterKind::Typed)
            throw Exception(ErrorCodes::BAD_QUERY_PARAMETER,
                "Query parameter {} of kind {} cannot be used as a setting value", backQuote(param->name), getKindName(kind));

        change.value = resolveParameterValueAsField(param->name, param->type);
    }
}

void ReplaceQueryParameterVisitor::visitSetQuery(ASTSetQuery & set_query)
{
    visitSettingsChanges(set_query.changes);
}

void replaceQueryParametersInSettingsChanges(SettingsChanges & changes, const NameToNameMap & parameters)
{
    ReplaceQueryParameterVisitor(parameters).visitSettingsChanges(changes);
}

void ReplaceQueryParameterVisitor::visitIdentifier(ASTPtr & ast)
{
    auto ast_identifier = dynamic_pointer_cast<ASTIdentifier>(ast);
    if (ast_identifier->children.empty())
        return;

    bool replaced_parameter = false;
    auto & name_parts = ast_identifier->name_parts;
    for (size_t i = 0, j = 0, size = name_parts.size(); i < size; ++i)
    {
        if (name_parts[i].empty())
        {
            const auto & ast_param = ast_identifier->children[j]->as<ASTQueryParameter &>();
            ++j;
            name_parts[i] = getParamValue(ast_param.name);
            if (name_parts[i].empty())
                throw Exception(ErrorCodes::BAD_QUERY_PARAMETER, "Empty Identifier part after parameter {} substitution",
                    backQuote(ast_param.name));
            replaced_parameter = true;
        }
    }

    /// Do not touch AST if there are no parameters
    if (!replaced_parameter)
        return;

    /// FIXME: what should this mean?
    if (!ast_identifier->semantic->special && name_parts.size() >= 2)
        ast_identifier->semantic->table = ast_identifier->name_parts.end()[-2];

    ast_identifier->resetFullName();
    ast_identifier->children.clear();
}

void ReplaceQueryParameterVisitor::resolveParameterizedAlias(ASTPtr & ast)
{
    auto ast_with_alias = boost::dynamic_pointer_cast<ASTWithAlias>(ast);
    if (!ast_with_alias)
        return;

    if (ast_with_alias->parametrised_alias)
        setAlias(ast, getParamValue(ast_with_alias->parametrised_alias->name));
}
}
