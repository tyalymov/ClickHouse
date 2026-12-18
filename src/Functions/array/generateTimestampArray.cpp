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
#include <base/arithmeticOverflow.h>


namespace DB
{

namespace ErrorCodes
{
    extern const int ARGUMENT_OUT_OF_BOUND;
    extern const int BAD_ARGUMENTS;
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
        ColumnPtr start = castColumn(arguments[0], internal_type);
        ColumnPtr end = castColumn(arguments[1], internal_type);

        /// The length of the step in ticks is exact, because `scale` is not less than the scale of the unit.
        Int64 step_ticks;
        if (common::mulOverflow(step, kind.toAvgNanoseconds() / DecimalUtils::scaleMultiplier<Int64>(9 - scale), step_ticks))
            step_ticks = step > 0 ? std::numeric_limits<Int64>::max() : std::numeric_limits<Int64>::min();

        auto ticks = internal_type->createColumn();
        auto & data = assert_cast<ColumnDateTime64 &>(*ticks).getData();
        auto offsets = ColumnArray::ColumnOffsets::create(input_rows_count);
        auto & offsets_data = offsets->getData();

        for (size_t row = 0; row < input_rows_count; ++row)
        {
            Int64 value = start->getInt(row);
            const Int64 last = end->getInt(row);
            const size_t row_begin = data.size();
            while (step > 0 ? value <= last : value >= last)
            {
                if (data.size() - row_begin == max_elements)
                    throw Exception(
                        ErrorCodes::ARGUMENT_OUT_OF_BOUND,
                        "Function {} cannot return an array of more than {} elements",
                        getName(),
                        max_elements);
                data.push_back(value);
                if (common::addOverflow(value, step_ticks, value))
                    break;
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
