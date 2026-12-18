#include <Columns/ColumnArray.h>
#include <Columns/ColumnsNumber.h>
#include <Common/DateLUT.h>
#include <Common/DateLUTImpl.h>
#include <Common/IntervalKind.h>
#include <Common/assert_cast.h>
#include <DataTypes/DataTypeArray.h>
#include <DataTypes/DataTypeDate32.h>
#include <DataTypes/DataTypeInterval.h>
#include <DataTypes/getLeastSupertype.h>
#include <Functions/FunctionFactory.h>
#include <Functions/FunctionHelpers.h>
#include <Functions/IFunction.h>
#include <Interpreters/castColumn.h>
#include <base/arithmeticOverflow.h>
#include <base/defines.h>


namespace DB
{

namespace ErrorCodes
{
    extern const int ARGUMENT_OUT_OF_BOUND;
    extern const int BAD_ARGUMENTS;
}

namespace
{

constexpr size_t max_elements = 1'000'000;

bool isDateInterval(const IDataType & type)
{
    const auto * interval = checkAndGetDataType<DataTypeInterval>(&type);
    if (!interval)
        return false;
    switch (interval->getKind())
    {
        case IntervalKind::Kind::Day:
        case IntervalKind::Kind::Week:
        case IntervalKind::Kind::Month:
        case IntervalKind::Kind::Quarter:
        case IntervalKind::Kind::Year:
            return true;
        default:
            return false;
    }
}

/// Moves `day` (days since 1970-01-01) by `step` units of `kind`.
/// Returns false if the result is outside the calendar, which means that no further element fits.
bool advanceDate(Int64 & day, IntervalKind kind, Int64 step, const DateLUTImpl & lut)
{
    Int64 months = 0;
    switch (kind.getKind())
    {
        case IntervalKind::Kind::Day:
            return !common::addOverflow(day, step, day);
        case IntervalKind::Kind::Week:
        {
            Int64 days;
            return !common::mulOverflow(step, Int64{7}, days) && !common::addOverflow(day, days, day);
        }
        case IntervalKind::Kind::Month:
            months = step;
            break;
        case IntervalKind::Kind::Quarter:
            if (common::mulOverflow(step, Int64{3}, months))
                return false;
            break;
        case IntervalKind::Kind::Year:
            if (common::mulOverflow(step, Int64{12}, months))
                return false;
            break;
        default:
            UNREACHABLE();
    }

    /// `addMonths` saturates at the ends of the calendar instead of failing, so the target month is checked first.
    ExtendedDayNum current(static_cast<Int32>(day));
    Int64 month_index = Int64{lut.toYear(current)} * 12 + lut.toMonth(current) - 1;
    if (common::addOverflow(month_index, months, month_index) || month_index < 0 || month_index >= 12 * (DATE_LUT_MAX_REPRESENTABLE_YEAR + 1))
        return false;

    day = lut.addMonths(current, months);
    return true;
}


class FunctionGenerateDateArray final : public IFunction
{
public:
    static constexpr auto name = "generate_date_array";
    static FunctionPtr create(ContextPtr) { return std::make_shared<FunctionGenerateDateArray>(); }

    String getName() const override { return name; }
    bool isVariadic() const override { return true; }
    size_t getNumberOfArguments() const override { return 0; }
    bool useDefaultImplementationForConstants() const override { return true; }
    ColumnNumbers getArgumentsThatAreAlwaysConstant() const override { return {2}; }
    bool isSuitableForShortCircuitArgumentsExecution(const DataTypesWithConstInfo & /*arguments*/) const override { return true; }

    DataTypePtr getReturnTypeImpl(const ColumnsWithTypeAndName & arguments) const override
    {
        FunctionArgumentDescriptors mandatory_args{
            {"start", static_cast<FunctionArgumentDescriptor::TypeValidator>(&isDateOrDate32), nullptr, "Date or Date32"},
            {"end", static_cast<FunctionArgumentDescriptor::TypeValidator>(&isDateOrDate32), nullptr, "Date or Date32"},
        };
        FunctionArgumentDescriptors optional_args{
            {"step", &isDateInterval, &isConstArgumentColumn, "const Interval of DAY, WEEK, MONTH, QUARTER or YEAR"},
        };
        validateFunctionArguments(*this, arguments, mandatory_args, optional_args);

        return make_intrusive<DataTypeArray>(getLeastSupertype(DataTypes{arguments[0].type, arguments[1].type}));
    }

    ColumnPtr executeImpl(const ColumnsWithTypeAndName & arguments, const DataTypePtr & result_type, size_t input_rows_count) const override
    {
        IntervalKind kind = IntervalKind::Kind::Day;
        Int64 step = 1;
        if (arguments.size() == 3)
        {
            kind = assert_cast<const DataTypeInterval &>(*arguments[2].type).getKind();
            step = arguments[2].column->getInt(0);
        }
        if (step == 0)
            throw Exception(ErrorCodes::BAD_ARGUMENTS, "The step of function {} must not be zero", getName());

        const auto & lut = DateLUT::instance("UTC");
        auto days = ColumnInt32::create();
        auto offsets = ColumnArray::ColumnOffsets::create(input_rows_count);
        auto & data = days->getData();
        auto & offsets_data = offsets->getData();

        for (size_t row = 0; row < input_rows_count; ++row)
        {
            Int64 day = arguments[0].column->getInt(row);
            const Int64 end = arguments[1].column->getInt(row);
            const size_t row_begin = data.size();
            while (step > 0 ? day <= end : day >= end)
            {
                if (data.size() - row_begin == max_elements)
                    throw Exception(
                        ErrorCodes::ARGUMENT_OUT_OF_BOUND,
                        "Function {} cannot return an array of more than {} elements",
                        getName(),
                        max_elements);
                data.push_back(static_cast<Int32>(day));
                if (!advanceDate(day, kind, step, lut))
                    break;
            }
            offsets_data[row] = data.size();
        }

        const auto & element_type = assert_cast<const DataTypeArray &>(*result_type).getNestedType();
        ColumnPtr elements = castColumn({std::move(days), make_intrusive<DataTypeDate32>(), ""}, element_type);
        return ColumnArray::create(std::move(elements), std::move(offsets));
    }
};

}

REGISTER_FUNCTION(GenerateDateArray)
{
    FunctionDocumentation::Description description = R"(
Returns an array of dates from `start` to `end`, both included, `step` apart.
Each date is the previous one plus `step`.
With a step in months, quarters or years, a day that does not exist in the next month becomes the last day of that month, and the following dates keep the smaller day: `2024-01-31`, `2024-02-29`, `2024-03-29`.
A negative `step` gives a descending array.
The array can have at most 1,000,000 elements.
    )";
    FunctionDocumentation::Syntax syntax = R"(
generate_date_array(start, end[, step])
    )";
    FunctionDocumentation::Arguments arguments =
    {
        {"start", "The first date of the array.", {"Date", "Date32"}},
        {"end", "The last date that the array can contain.", {"Date", "Date32"}},
        {"step", "Optional. The distance between neighboring dates, in days, weeks, months, quarters or years. Must be a constant and not zero. Default: `INTERVAL 1 DAY`.", {"Interval"}}
    };
    FunctionDocumentation::ReturnedValue returned_value = {"Returns an array of dates. Its type is `Array(Date32)` if `start` or `end` is `Date32`, otherwise `Array(Date)`.", {"Array(Date)", "Array(Date32)"}};
    FunctionDocumentation::Examples examples =
    {
        {"Default step", R"(
SELECT generate_date_array(toDate('2024-03-07'), toDate('2024-03-11')) AS res
        )",
        R"(
┌─res────────────────────────────────────────────────────────────────┐
│ ['2024-03-07','2024-03-08','2024-03-09','2024-03-10','2024-03-11'] │
└────────────────────────────────────────────────────────────────────┘
        )"},
        {"Monthly", R"(
SELECT generate_date_array(toDate('2024-03-07'), toDate('2024-08-07'), INTERVAL 1 MONTH) AS res
        )",
        R"(
┌─res─────────────────────────────────────────────────────────────────────────────┐
│ ['2024-03-07','2024-04-07','2024-05-07','2024-06-07','2024-07-07','2024-08-07'] │
└─────────────────────────────────────────────────────────────────────────────────┘
        )"},
        {"Descending", R"(
SELECT generate_date_array(toDate('2024-03-02'), toDate('2024-02-27'), INTERVAL -1 DAY) AS res
        )",
        R"(
┌─res────────────────────────────────────────────────────────────────┐
│ ['2024-03-02','2024-03-01','2024-02-29','2024-02-28','2024-02-27'] │
└────────────────────────────────────────────────────────────────────┘
        )"},
        {"End of month", R"(
SELECT generate_date_array(toDate('2024-01-31'), toDate('2024-05-31'), INTERVAL 1 MONTH) AS res
        )",
        R"(
┌─res────────────────────────────────────────────────────────────────┐
│ ['2024-01-31','2024-02-29','2024-03-29','2024-04-29','2024-05-29'] │
└────────────────────────────────────────────────────────────────────┘
        )"}
    };
    FunctionDocumentation::IntroducedIn introduced_in = {27, 1};
    FunctionDocumentation::Category category = FunctionDocumentation::Category::Array;
    FunctionDocumentation documentation = {description, syntax, arguments, {}, returned_value, examples, introduced_in, category};

    factory.registerFunction<FunctionGenerateDateArray>(documentation, FunctionFactory::Case::Insensitive);
}

}
