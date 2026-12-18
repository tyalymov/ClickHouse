#include <Columns/ColumnArray.h>
#include <Columns/ColumnsDateTime.h>
#include <Common/IntervalKind.h>
#include <Common/assert_cast.h>
#include <Core/DecimalFunctions.h>
#include <DataTypes/DataTypeArray.h>
#include <DataTypes/DataTypeDateTime.h>
#include <DataTypes/DataTypeDateTime64.h>
#include <DataTypes/DataTypeInterval.h>
#include <DataTypes/DataTypesDecimal.h>
#include <DataTypes/getLeastSupertype.h>
#include <Functions/FunctionFactory.h>
#include <Functions/FunctionHelpers.h>
#include <Functions/IFunction.h>
#include <Interpreters/castColumn.h>


namespace DB
{

namespace ErrorCodes
{
    extern const int ARGUMENT_OUT_OF_BOUND;
    extern const int BAD_ARGUMENTS;
    extern const int DECIMAL_OVERFLOW;
}

namespace
{

/// BigQuery has a limit of the same order.
constexpr size_t max_elements = 1'000'000;

bool isTimestampInterval(const IDataType & type)
{
    const auto * interval = checkAndGetDataType<DataTypeInterval>(&type);
    if (!interval)
        return false;
    switch (interval->getKind())
    {
        case IntervalKind::Kind::Nanosecond:
        case IntervalKind::Kind::Microsecond:
        case IntervalKind::Kind::Millisecond:
        case IntervalKind::Kind::Second:
        case IntervalKind::Kind::Minute:
        case IntervalKind::Kind::Hour:
        case IntervalKind::Kind::Day:
            return true;
        default:
            return false;
    }
}

UInt32 scaleOfInterval(IntervalKind kind)
{
    switch (kind.getKind())
    {
        case IntervalKind::Kind::Nanosecond:
            return 9;
        case IntervalKind::Kind::Microsecond:
            return 6;
        case IntervalKind::Kind::Millisecond:
            return 3;
        default:
            return 0;
    }
}


class FunctionGenerateTimestampArray final : public IFunction
{
public:
    static constexpr auto name = "generate_timestamp_array";
    static FunctionPtr create(ContextPtr) { return std::make_shared<FunctionGenerateTimestampArray>(); }

    String getName() const override { return name; }
    size_t getNumberOfArguments() const override { return 3; }
    bool useDefaultImplementationForConstants() const override { return true; }
    ColumnNumbers getArgumentsThatAreAlwaysConstant() const override { return {2}; }
    bool isSuitableForShortCircuitArgumentsExecution(const DataTypesWithConstInfo & /*arguments*/) const override { return true; }

    DataTypePtr getReturnTypeImpl(const ColumnsWithTypeAndName & arguments) const override
    {
        FunctionArgumentDescriptors mandatory_args{
            {"start", static_cast<FunctionArgumentDescriptor::TypeValidator>(&isDateTimeOrDateTime64), nullptr, "DateTime or DateTime64"},
            {"end", static_cast<FunctionArgumentDescriptor::TypeValidator>(&isDateTimeOrDateTime64), nullptr, "DateTime or DateTime64"},
            {"step", &isTimestampInterval, &isConstArgumentColumn, "const Interval of NANOSECOND to DAY"},
        };
        validateFunctionArguments(*this, arguments, mandatory_args);

        DataTypePtr common = getLeastSupertype(DataTypes{arguments[0].type, arguments[1].type});
        IntervalKind kind = assert_cast<const DataTypeInterval &>(*arguments[2].type).getKind();
        UInt32 scale = std::max(tryGetDecimalScale(*common).value_or(0), scaleOfInterval(kind));
        if (WhichDataType(common).isDateTime() && scale == 0)
            return make_intrusive<DataTypeArray>(common);
        return make_intrusive<DataTypeArray>(make_intrusive<DataTypeDateTime64>(scale, dynamic_cast<const TimezoneMixin &>(*common)));
    }

    ColumnPtr executeImpl(const ColumnsWithTypeAndName & arguments, const DataTypePtr & result_type, size_t input_rows_count) const override
    {
        IntervalKind kind = assert_cast<const DataTypeInterval &>(*arguments[2].type).getKind();
        Int64 step = arguments[2].column->getInt(0);
        if (step == 0)
            throw Exception(ErrorCodes::BAD_ARGUMENTS, "The step of function {} must not be zero", getName());

        const auto & element_type = assert_cast<const DataTypeArray &>(*result_type).getNestedType();
        UInt32 scale = tryGetDecimalScale(*element_type).value_or(0);
        DataTypePtr internal_type = make_intrusive<DataTypeDateTime64>(scale, dynamic_cast<const TimezoneMixin &>(*element_type));

        /// Not `castColumn`, because it saturates a value that does not fit the result scale.
        const Int64 multipliers[2] = {
            DecimalUtils::scaleMultiplier<Int64>(scale - tryGetDecimalScale(*arguments[0].type).value_or(0)),
            DecimalUtils::scaleMultiplier<Int64>(scale - tryGetDecimalScale(*arguments[1].type).value_or(0))};
        auto rescale = [&](size_t arg, size_t row)
        {
            Int128 value = Int128(arguments[arg].column->getInt(row)) * multipliers[arg];
            if (value != static_cast<Int64>(value))
                throw Exception(
                    ErrorCodes::DECIMAL_OVERFLOW,
                    "Argument {} of function {} cannot be represented with the scale {} of the result",
                    arg + 1,
                    getName(),
                    scale);
            return value;
        };

        /// `Int128`, because the step in ticks can exceed `Int64`; the scale is not less than the scale of the unit.
        const Int128 step_ticks = Int128(step) * (kind.toAvgNanoseconds() / DecimalUtils::scaleMultiplier<Int64>(9 - scale));

        auto ticks = internal_type->createColumn();
        auto & data = assert_cast<ColumnDateTime64 &>(*ticks).getData();
        auto offsets = ColumnArray::ColumnOffsets::create(input_rows_count);
        auto & offsets_data = offsets->getData();

        for (size_t row = 0; row < input_rows_count; ++row)
        {
            Int128 value = rescale(0, row);
            const Int128 last = rescale(1, row);
            const size_t row_begin = data.size();
            while (step > 0 ? value <= last : value >= last)
            {
                if (data.size() - row_begin == max_elements)
                    throw Exception(
                        ErrorCodes::ARGUMENT_OUT_OF_BOUND,
                        "Function {} cannot return an array of more than {} elements",
                        getName(),
                        max_elements);
                data.push_back(static_cast<Int64>(value));
                value += step_ticks;
            }
            offsets_data[row] = data.size();
        }

        ColumnPtr elements = castColumn({std::move(ticks), internal_type, ""}, element_type);
        return ColumnArray::create(std::move(elements), std::move(offsets));
    }
};

}

REGISTER_FUNCTION(GenerateTimestampArray)
{
    FunctionDocumentation::Description description = R"(
Returns an array of timestamps from `start` to `end`, both included, `step` apart.
`step` is an interval from `NANOSECOND` to `DAY`, a day is always 86400 seconds.
The elements have the common type of `start` and `end`; if `step` is finer than its precision, they are `DateTime64` with the precision of `step`.
A negative `step` gives a descending array.
The array can have at most 1,000,000 elements.
    )";
    FunctionDocumentation::Syntax syntax = R"(
generate_timestamp_array(start, end, step)
    )";
    FunctionDocumentation::Arguments arguments =
    {
        {"start", "The first timestamp of the array.", {"DateTime", "DateTime64"}},
        {"end", "The last timestamp that the array can contain.", {"DateTime", "DateTime64"}},
        {"step", "The distance between neighbouring timestamps, from nanoseconds to days. Must be a constant and not zero.", {"Interval"}}
    };
    FunctionDocumentation::ReturnedValue returned_value = {"Returns an array of timestamps.", {"Array(DateTime)", "Array(DateTime64)"}};
    FunctionDocumentation::Examples examples =
    {
        {"Hourly", R"(
SELECT generate_timestamp_array(toDateTime('2024-03-07 10:00:00', 'UTC'), toDateTime('2024-03-07 12:00:00', 'UTC'), INTERVAL 1 HOUR) AS res
        )",
        R"(
┌─res──────────────────────────────────────────────────────────────────┐
│ ['2024-03-07 10:00:00','2024-03-07 11:00:00','2024-03-07 12:00:00'] │
└─────────────────────────────────────────────────────────────────────┘
        )"},
        {"Milliseconds", R"(
SELECT generate_timestamp_array(toDateTime64('2024-03-07 10:00:00', 3, 'UTC'), toDateTime64('2024-03-07 10:00:00.750', 3, 'UTC'), INTERVAL 250 MILLISECOND) AS res
        )",
        R"(
┌─res────────────────────────────────────────────────────────────────────────────────────────────────────────┐
│ ['2024-03-07 10:00:00.000','2024-03-07 10:00:00.250','2024-03-07 10:00:00.500','2024-03-07 10:00:00.750'] │
└───────────────────────────────────────────────────────────────────────────────────────────────────────────┘
        )"},
        {"A step finer than the arguments", R"(
SELECT generate_timestamp_array(toDateTime('2024-03-07 10:00:00', 'UTC'), toDateTime('2024-03-07 10:00:01', 'UTC'), INTERVAL 500 MILLISECOND) AS res
        )",
        R"(
┌─res──────────────────────────────────────────────────────────────────────────────┐
│ ['2024-03-07 10:00:00.000','2024-03-07 10:00:00.500','2024-03-07 10:00:01.000'] │
└─────────────────────────────────────────────────────────────────────────────────┘
        )"}
    };
    FunctionDocumentation::IntroducedIn introduced_in = {27, 1};
    FunctionDocumentation::Category category = FunctionDocumentation::Category::Array;
    FunctionDocumentation documentation = {description, syntax, arguments, {}, returned_value, examples, introduced_in, category};

    factory.registerFunction<FunctionGenerateTimestampArray>(documentation, FunctionFactory::Case::Insensitive);
}

}
