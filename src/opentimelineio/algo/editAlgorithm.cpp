// SPDX-License-Identifier: Apache-2.0
// Copyright Contributors to the OpenTimelineIO project

#include <iostream>

#include "opentimelineio/algo/editAlgorithm.h"

#include "opentimelineio/effect.h"
#include "opentimelineio/gap.h"
#include "opentimelineio/linearTimeWarp.h"
#include "opentimelineio/track.h"
#include "opentimelineio/transition.h"

namespace otime = opentime::OPENTIME_VERSION_NS;

using otime::RationalTime;
using otime::TimeRange;

namespace opentimelineio { namespace OPENTIMELINEIO_VERSION_NS {
namespace algo {

#include <iostream>

inline std::ostream&
operator<<(std::ostream& os, const RationalTime& value)
{
    os << std::fixed << value.value() << "/" << value.rate();
    return os;
}

inline std::ostream&
operator<<(std::ostream& os, const TimeRange& value)
{
    os << std::fixed << value.start_time().value() << "/"
       << value.duration().value() << "/" << value.duration().rate();
    return os;
}

namespace {

// We are not testing values outside of one million seconds.
// At one million second, and double precision, the smallest
// resolvable number that can be added to one million and return
// a new value one million + epsilon is 5.82077e-11.
//
// This was calculated by searching iteratively for epsilon
// around 1,000,000, with epsilon starting from 1 and halved
// at every iteration, until epsilon when added to 1,000,000
// resulted in 1,000,000.
constexpr double double_epsilon = 5.82077e-11;

inline bool
isEqual(double a, double b)
{
    return (std::abs(a - b) <= double_epsilon);
}

} // namespace

void
overwrite(
    Item*            item,
    Composition*     composition,
    TimeRange const& range,
    bool const       remove_transitions,
    Item*            fill_template,
    ErrorStatus*     error_status)
{
    const TimeRange    composition_range = composition->trimmed_range();
    const RationalTime start_time        = range.start_time();
    if (start_time >= composition_range.end_time_exclusive())
    {
        // Append the item and a possible fill (gap).
        const RationalTime fill_duration =
            range.start_time() - composition_range.end_time_exclusive();
        if (!isEqual(fill_duration.value(), 0.0))
        {
            const TimeRange fill_range = TimeRange(
                RationalTime(0.0, fill_duration.rate()),
                fill_duration);
            if (!fill_template)
                fill_template = new Gap(fill_range);
            composition->append_child(fill_template);
        }
        composition->append_child(item);
    }
    else if (
        start_time < composition_range.start_time()
        && range.end_time_exclusive() < composition_range.start_time())
    {
        const RationalTime fill_duration =
            composition_range.start_time() - start_time - range.duration();
        if (!isEqual(fill_duration.value(), 0.0))
        {
            const TimeRange fill_range = TimeRange(
                RationalTime(0.0, fill_duration.rate()),
                fill_duration);
            if (!fill_template)
                fill_template = new Gap(fill_range);
            composition->insert_child(0, fill_template);
        }
        composition->insert_child(0, item);
    }
    else
    {
        // Check for transitions to remove first.
        if (remove_transitions)
        {
            auto transitions = composition->find_children<Transition>(
                error_status,
                range,
                true);
            if (!transitions.empty())
            {
                for (const auto& transition: transitions)
                {
                    int index = composition->index_of_child(transition);
                    if (index < 0
                        || static_cast<size_t>(index)
                               >= composition->children().size())
                        continue;
                    composition->remove_child(index);
                }
            }
        }

        // Find the items to overwrite.
        auto items =
            composition->find_children<Item>(error_status, range, true);
        if (items.empty())
        {
            if (error_status)
                *error_status = ErrorStatus::NOT_AN_ITEM;
            return;
        }
        const auto first_range =
            composition->trimmed_range_of_child(items.front());
        if (!first_range)
        {
            if (error_status)
                *error_status = ErrorStatus::INVALID_TIME_RANGE;
            return;
        }
        TimeRange item_range = *first_range;
        if (1 == items.size() && item_range.contains(range, 0.0))
        {
            auto first_item = items.front();

            bool is_fill_fit = false;

            // We check if we are replacing a gap with a clip with timewarp,
            // which is the special case of fill() ReferencePoint::Fit.
            if (dynamic_retainer_cast<Gap>(first_item))
            {
                auto effects = item->effects();
                for (auto& effect: effects)
                {
                    if (dynamic_retainer_cast<LinearTimeWarp>(effect))
                    {
                        is_fill_fit = true;
                        break;
                    }
                }
            }

            // The item overwrites a portion inside an item.
            const RationalTime first_duration =
                range.start_time() - item_range.start_time();
            const RationalTime second_duration =
                item_range.duration() - range.duration() - first_duration;
            int       first_index   = composition->index_of_child(first_item);
            int       insert_index  = first_index;
            TimeRange trimmed_range = first_item->trimmed_range();
            TimeRange source_range(trimmed_range.start_time(), first_duration);
            if (isEqual(first_duration.value(), 0.0))
            {
                composition->remove_child(first_index);
            }
            else
            {
                first_item->set_source_range(source_range);
                ++insert_index;
            }
            item_range = item->trimmed_range();
            if (range.duration() < item_range.duration() && !is_fill_fit)
                item->set_source_range(
                    TimeRange(item_range.start_time(), range.duration()));
            composition->insert_child(insert_index, item);
            if (!isEqual(second_duration.value(), 0.0))
            {
                auto cloned_item = items.front()->clone(error_status);
                if (!cloned_item)
                {
                    // error_status was already set within clone()
                    return;
                }
                auto second_item = dynamic_cast<Item*>(cloned_item);
                if (!second_item)
                {
                    if (error_status)
                        *error_status = ErrorStatus::TYPE_MISMATCH;
                    return;
                }
                trimmed_range = second_item->trimmed_range();
                source_range  = TimeRange(
                    trimmed_range.start_time() + first_duration
                        + range.duration(),
                    second_duration);
                ++insert_index;
                second_item->set_source_range(source_range);
                composition->insert_child(insert_index, second_item);
            }
        }
        else
        {
            // Determine if the first item is partially overwritten.
            int       insert_index = composition->index_of_child(items.front());
            bool      first_partial = false;
            TimeRange first_source_range;
            if (item_range.start_time() < range.start_time())
            {
                first_partial                 = true;
                const TimeRange trimmed_range = items.front()->trimmed_range();
                first_source_range            = TimeRange(
                    trimmed_range.start_time(),
                    range.start_time() - item_range.start_time());
                ++insert_index;
            }

            // Determine if the last item is partially overwritten.
            bool      last_partial = false;
            TimeRange last_source_range;
            if (items.size() >= 1)
            {
                const auto last_range =
                    composition->trimmed_range_of_child(items.back());
                if (!last_range)
                {
                    if (error_status)
                        *error_status = ErrorStatus::INVALID_TIME_RANGE;
                    return;
                }
                item_range = *last_range;
                if (item_range.end_time_inclusive()
                    > range.end_time_inclusive())
                {
                    last_partial = true;
                    const TimeRange trimmed_range =
                        items.back()->trimmed_range();
                    if (items.size() == 1)
                    {
                        RationalTime duration = item_range.end_time_inclusive()
                                                - range.end_time_inclusive();
                        duration += range.start_time();
                        last_source_range = TimeRange(
                            trimmed_range.start_time() + range.duration(),
                            duration);
                    }
                    else
                    {
                        const RationalTime overwritten =
                            range.end_time_exclusive()
                            - item_range.start_time();
                        last_source_range = TimeRange(
                            trimmed_range.start_time() + overwritten,
                            trimmed_range.duration() - overwritten);
                    }
                }
            }

            // Adjust the first and last items.
            if (first_partial)
            {
                items.front()->set_source_range(first_source_range);
                items.erase(items.begin());
            }
            if (last_partial)
            {
                items.back()->set_source_range(last_source_range);
                items.erase(items.end() - 1);
            }

            // Remove the completely overwritten items.
            while (!items.empty())
            {
                composition->remove_child(
                    composition->index_of_child(items.back()));
                items.pop_back();
            }

            // Insert the item.
            const TimeRange trimmed_range = item->trimmed_range();
            item->set_source_range(
                TimeRange(trimmed_range.start_time(), range.duration()));
            composition->insert_child(insert_index, item);
        }
    }
}

void
insert(
    Item* const         insert_item,
    Composition*        composition,
    RationalTime const& time,
    bool const          remove_transitions,
    Item*               fill_template,
    ErrorStatus*        error_status)
{
    // Check for transitions to remove first.
    if (remove_transitions)
    {
        TimeRange range(time, RationalTime(1.0, time.rate()));
        auto      transitions =
            composition->find_children<Transition>(error_status, range, true);
        if (!transitions.empty())
        {
            for (const auto& transition: transitions)
            {
                int index = composition->index_of_child(transition);
                if (index < 0
                    || static_cast<size_t>(index)
                           >= composition->children().size())
                    continue;
                composition->remove_child(index);
            }
        }
    }

    const TimeRange composition_range = composition->trimmed_range();

    // Find the item to insert into.
    auto item = dynamic_retainer_cast<Item>(
        composition->child_at_time(time, error_status));
    if (!item)
    {
        if (time >= composition_range.end_time_exclusive())
        {
            // Append the item and a possible fill (gap).
            const RationalTime fill_duration =
                time - composition_range.end_time_exclusive();
            if (!isEqual(fill_duration.value(), 0.0))
            {
                const TimeRange fill_range = TimeRange(
                    RationalTime(0.0, fill_duration.rate()),
                    fill_duration);
                if (!fill_template)
                    fill_template = new Gap(fill_range);
                composition->append_child(fill_template);
            }
            composition->append_child(insert_item);
        }
        else if (time < composition_range.start_time())
        {
            composition->insert_child(0, insert_item);
        }
        else
        {
            if (error_status)
                *error_status = ErrorStatus::INTERNAL_ERROR;
        }
        return;
    }

    const int       index = composition->index_of_child(item);
    const TimeRange range = composition->trimmed_range_of_child_at_index(index);
    int             insert_index = index;

    // Item is partially split
    bool            split = false;
    const TimeRange first_source_range(
        item->trimmed_range().start_time(),
        time - range.start_time());
    if (!isEqual(first_source_range.duration().value(), 0.0))
    {
        split = true;
        item->set_source_range(first_source_range);
        ++insert_index;
    }

    // Insert the new item
    composition->insert_child(insert_index, insert_item);

    // Second item from splitting item
    if (split)
    {
        const TimeRange second_source_range(
            first_source_range.end_time_exclusive(),
            range.end_time_exclusive() - time);
        // Clone the item for the second partially overwritten item.
        if (!isEqual(second_source_range.duration().value(), 0.0))
        {
            auto cloned_item = item->clone(error_status);
            if (!cloned_item)
            {
                // error_status was already set within clone()
                return;
            }
            auto second_item = dynamic_cast<Item*>(cloned_item);
            if (!second_item)
            {
                if (error_status)
                    *error_status = ErrorStatus::TYPE_MISMATCH;
                return;
            }
            second_item->set_source_range(second_source_range);
            composition->insert_child(insert_index + 1, second_item);
        }
    }
}

void
trim(
    Item*               item,
    RationalTime const& delta_in,
    RationalTime const& delta_out,
    Item*               fill_template,
    ErrorStatus*        error_status)
{
    Composition* composition = item->parent();
    if (!composition)
    {
        if (error_status)
            *error_status = ErrorStatus::NOT_A_CHILD_OF;
        return;
    }
    auto      children = composition->children();
    const int index    = composition->index_of_child(item);
    if (index < 0)
    {
        if (error_status)
            *error_status = ErrorStatus::NOT_AN_ITEM;
        return;
    }

    const TimeRange range              = item->trimmed_range();
    RationalTime    start_time         = range.start_time();
    RationalTime    end_time_exclusive = range.end_time_exclusive();
    if (delta_out.value() != 0.0)
    {
        const int next_index = index + 1;
        if (static_cast<size_t>(next_index) < children.size())
        {
            auto next     = dynamic_retainer_cast<Item>(children[next_index]);
            auto gap_next = dynamic_retainer_cast<Gap>(children[next_index]);
            if (gap_next)
            {
                end_time_exclusive += delta_out;
                const TimeRange gap_range = gap_next->trimmed_range();
                gap_next->set_source_range(TimeRange(
                    gap_range.start_time(),
                    gap_range.duration() - delta_out));
            }
            else if (delta_out.value() < 0.0)
            {
                end_time_exclusive += delta_out;

                const RationalTime fill_duration = -delta_out;
                const TimeRange    fill_range    = TimeRange(
                    RationalTime(0.0, fill_duration.rate()),
                    fill_duration);
                if (!fill_template)
                    fill_template = new Gap(fill_range);
                composition->insert_child(next_index, fill_template);
            }
        }
    }
    // The start is adjusted after the end, since a fill inserted before the
    // item changes its index.
    if (delta_in.value() != 0.0)
    {
        auto gap_previous =
            index > 0 ? dynamic_retainer_cast<Gap>(children[index - 1])
                      : nullptr;
        if (gap_previous)
        {
            start_time += delta_in;
            const TimeRange gap_range = gap_previous->trimmed_range();
            gap_previous->set_source_range(TimeRange(
                gap_range.start_time(),
                gap_range.duration() + delta_in));
        }
        else if (index > 0 && delta_in.value() > 0.0)
        {
            start_time += delta_in;
            const TimeRange fill_range(
                RationalTime(0.0, delta_in.rate()),
                delta_in);
            if (!fill_template || fill_template->parent())
                fill_template = new Gap(fill_range);
            composition->insert_child(index, fill_template);
        }
        else if (index == 0)
        {
            start_time += delta_in;
        }
    }
    const TimeRange new_range =
        TimeRange::range_from_start_end_time(start_time, end_time_exclusive);
    item->set_source_range(new_range);
}

void
slice(
    Composition*        composition,
    RationalTime const& time,
    bool const          remove_transitions,
    ErrorStatus*        error_status)
{
    auto item = dynamic_retainer_cast<Item>(
        composition->child_at_time(time, error_status));
    if (!item)
    {
        if (error_status)
            *error_status = ErrorStatus::NOT_AN_ITEM;
        return;
    }

    const int       index = composition->index_of_child(item);
    const TimeRange range = composition->trimmed_range_of_child_at_index(index);

    // Check for slice at start of clip (invalid slice)
    const RationalTime duration = time - range.start_time();
    if (isEqual(duration.value(), 0.0))
        return;

    // Accumulate intersecting transitions
    std::vector<Transition*> transitions;
    if (auto track = dynamic_cast<Track*>(composition))
    {
        const auto neighbors = track->neighbors_of(item, error_status);
        if (auto transition = dynamic_cast<Transition*>(neighbors.second.value))
        {
            const auto transition_range =
                track->trimmed_range_of_child(transition);
            if (transition_range && transition_range->contains(time))
            {
                transitions.push_back(transition);
            }
        }
        if (auto transition = dynamic_cast<Transition*>(neighbors.first.value))
        {
            const auto transition_range =
                track->trimmed_range_of_child(transition);
            if (transition_range && transition_range->contains(time))
            {
                transitions.push_back(transition);
            }
        }
    }

    // Remove transitions
    if (!transitions.empty())
    {
        if (remove_transitions)
        {
            for (auto transition: transitions)
            {
                const int child_index = composition->index_of_child(transition);
                composition->remove_child(child_index);
            }
        }
        else
        {
            if (error_status)
                *error_status = ErrorStatus::CANNOT_TRIM_TRANSITION;
            return;
        }
    }

    // Adjust the source range for the first slice.
    const TimeRange first_source_range(
        item->trimmed_range().start_time(),
        duration);

    item->set_source_range(first_source_range);

    // Clone the item for the second slice.
    auto cloned_item = item->clone(error_status);
    if (!cloned_item)
    {
        // error_status was already set within clone()
        return;
    }
    auto second_item = dynamic_cast<Item*>(cloned_item);
    if (!second_item)
    {
        if (error_status)
            *error_status = ErrorStatus::TYPE_MISMATCH;
        return;
    }
    const TimeRange second_source_range(
        first_source_range.start_time() + first_source_range.duration(),
        range.duration() - first_source_range.duration());
    if (!(isEqual(second_source_range.duration().value(), 0.0)))
    {
        second_item->set_source_range(second_source_range);
        composition->insert_child(static_cast<int>(index) + 1, second_item);
    }
}

void
slip(Item* item, RationalTime const& delta)
{
    const TimeRange range      = item->trimmed_range();
    RationalTime    start_time = range.start_time();
    start_time += delta;

    // Clamp to available range of media if present
    const TimeRange available_range = item->available_range();
    if (!isEqual(available_range.duration().value(), 0.0))
    {
        if (start_time < available_range.start_time())
        {
            start_time = available_range.start_time();
        }
        else if (
            start_time + range.duration()
            > available_range.end_time_exclusive())
        {
            //     S---E (move <- source start time so that E matches)
            // A-----E
            const RationalTime end_diff =
                start_time + range.duration()
                - available_range.end_time_exclusive();
            start_time -= end_diff;
        }
    }

    const TimeRange new_range(start_time, range.duration());
    item->set_source_range(new_range);
}

void
slide(Item* item, RationalTime const& delta)
{
    Composition* composition = item->parent();
    if (!composition)
    {
        return;
    }

    const int index = composition->index_of_child(item);

    // Exit early if we are at the first clip or if the delta is 0.
    if (index <= 0 || delta.value() == 0.0)
    {
        return;
    }

    auto            children = composition->children();
    auto            previous = dynamic_retainer_cast<Item>(children[index - 1]);
    const TimeRange range    = previous->trimmed_range();
    const TimeRange available_range = previous->available_range();
    RationalTime    offset          = delta;

    if (delta.value() < 0.0)
    {
        // Check we don't move left beyond the previous clip's duration
        if (range.duration() <= -delta)
        {
            return;
        }
    }
    else
    {
        // Check we don't move right beyond the previous clip's
        // available duration
        if (!isEqual(available_range.duration().value(), 0.0)
            && range.duration() + delta > available_range.duration())
        {
            offset = available_range.duration() - range.duration();
        }
    }

    const otime::TimeRange new_range(
        range.start_time(),
        range.duration() + offset);
    previous->set_source_range(new_range);
}

void
ripple(
    Item*               item,
    RationalTime const& delta_in,
    RationalTime const& delta_out,
    ErrorStatus*        error_status)
{
    if (error_status)
        *error_status = ErrorStatus::OK;

    const TimeRange range              = item->trimmed_range();
    RationalTime    start_time         = range.start_time();
    RationalTime    end_time_exclusive = range.end_time_exclusive();
    if (delta_in.value() != 0.0)
    {
        // Clamp the start between zero and one frame before the end.
        RationalTime in_offset = delta_in;
        if (start_time + delta_in < RationalTime(0.0, start_time.rate()))
        {
            in_offset = -start_time;
        }
        else if (start_time + delta_in >= end_time_exclusive)
        {
            in_offset = end_time_exclusive - start_time
                        - RationalTime(1.0, start_time.rate());
        }
        start_time += in_offset;
    }
    if (delta_out.value() != 0.0)
    {
        RationalTime out_offset = delta_out;
        if (delta_out.value() > 0.0)
        {
            const TimeRange available_range = item->available_range();

            // Check we don't move right beyond the clip's
            // available duration
            if (!(isEqual(available_range.duration().value(), 0.0))
                && range.duration() + delta_out > available_range.duration())
            {
                out_offset = available_range.duration() - range.duration();
            }
        }

        end_time_exclusive += out_offset;
    }
    const TimeRange new_range =
        TimeRange::range_from_start_end_time(start_time, end_time_exclusive);
    item->set_source_range(new_range);
}

void
roll(
    Item*               item,
    RationalTime const& delta_in,
    RationalTime const& delta_out,
    ErrorStatus*        error_status)
{
    Composition* composition = item->parent();
    if (!composition)
    {
        if (error_status)
            *error_status = ErrorStatus::NOT_A_CHILD_OF;
        return;
    }
    auto      children = composition->children();
    const int index    = composition->index_of_child(item);
    if (index < 0)
    {
        if (error_status)
            *error_status = ErrorStatus::NOT_AN_ITEM;
        return;
    }

    const TimeRange range              = item->trimmed_range();
    const TimeRange available_range    = item->available_range();
    RationalTime    start_time         = range.start_time();
    RationalTime    end_time_exclusive = range.end_time_exclusive();
    if (delta_in.value() != 0.0)
    {
        const RationalTime available_start_time = available_range.start_time();
        RationalTime       in_offset            = delta_in;
        if (-in_offset > start_time)
            in_offset = -start_time;
        if (index > 0)
        {
            auto previous = dynamic_retainer_cast<Item>(children[index - 1]);
            TimeRange previous_range = previous->trimmed_range();

            // Clamp to previous clip's range first, leaving it one frame
            const RationalTime duration = previous_range.duration();
            if (duration <= -in_offset)
            {
                in_offset = RationalTime(1.0, duration.rate()) - duration;
            }
            previous_range = TimeRange(
                previous_range.start_time(),
                previous_range.duration() + in_offset);
            previous->set_source_range(previous_range);
        }
        start_time += in_offset;

        // If available range present, clamp to its start_time.
        if (!(isEqual(available_range.duration().value(), 0.0)))
        {
            if (start_time < available_start_time)
                start_time = available_start_time;
        }
    }
    if (delta_out.value() != 0.0)
    {
        const size_t next_index = index + 1;
        if (next_index < children.size())
        {
            auto      next = dynamic_retainer_cast<Item>(children[next_index]);
            TimeRange next_range                 = next->trimmed_range();
            const TimeRange next_available_range = next->available_range();
            RationalTime    next_start_time      = next_range.start_time();
            RationalTime    out_offset           = delta_out;

            // If available range, clamp to it.
            RationalTime next_available_start_time(0.0, next_start_time.rate());
            if (!(isEqual(next_available_range.duration().value(), 0.0)))
                next_available_start_time = next_available_range.start_time();
            if (next_start_time + out_offset < next_available_start_time)
                out_offset = next_available_start_time - next_start_time;

            // Clamp to the next clip's range, leaving it one frame
            const RationalTime next_duration = next_range.duration();
            if (out_offset >= next_duration)
                out_offset =
                    next_duration - RationalTime(1.0, next_duration.rate());

            // Move the next item's start with this item's end, so that its
            // end in the parent does not change
            end_time_exclusive += out_offset;
            next_start_time += out_offset;
            next_range = TimeRange(next_start_time, next_duration - out_offset);
            next->set_source_range(next_range);
        }
    }
    const TimeRange new_range =
        TimeRange::range_from_start_end_time(start_time, end_time_exclusive);
    item->set_source_range(new_range);
}

void
fill(
    Item*                item,
    Composition*         track,
    RationalTime const&  track_time,
    ReferencePoint const reference_point,
    ErrorStatus*         error_status)
{
    // Find the gap to replace.
    auto gap = dynamic_retainer_cast<Gap>(
        track->child_at_time(track_time, error_status, true));
    if (!gap)
    {
        if (error_status)
            *error_status = ErrorStatus::NOT_A_GAP;
        return;
    }

    const auto gap_track_range_opt = track->trimmed_range_of_child(gap);
    if (!gap_track_range_opt)
    {
        if (error_status)
            *error_status = ErrorStatus::INVALID_TIME_RANGE;
        return;
    }

    const TimeRange clip_range      = item->trimmed_range();
    const TimeRange gap_range       = gap->trimmed_range();
    TimeRange       gap_track_range = *gap_track_range_opt;
    RationalTime    duration        = clip_range.duration();

    switch (reference_point)
    {
        case ReferencePoint::Sequence: {
            RationalTime       start_time     = clip_range.start_time();
            const RationalTime gap_start_time = gap_range.start_time();
            auto               cloned_item    = item->clone(error_status);
            if (!cloned_item)
            {
                // error_status was already set within clone()
                return;
            }
            auto track_item = dynamic_cast<Item*>(cloned_item);
            if (!track_item)
            {
                if (error_status)
                    *error_status = ErrorStatus::TYPE_MISMATCH;
                return;
            }

            // Check if start time is less than gap's start time (trim it if so)
            if (start_time < gap_start_time)
            {
                duration -= gap_start_time - start_time;
                start_time = gap_start_time;
            }

            // Check if end time is longer (trim it if it is)
            if (clip_range.end_time_exclusive()
                > gap_range.end_time_exclusive())
            {
                duration = gap_range.end_time_exclusive() - start_time;
            }
            const TimeRange new_clip_range(start_time, duration);
            track_item->set_source_range(new_clip_range);

            if (duration > gap_track_range.end_time_exclusive() - track_time)
            {
                duration = gap_track_range.end_time_exclusive() - track_time;
            }

            const TimeRange time_range(track_time, duration);
            overwrite(
                track_item,
                track,
                time_range,
                true,
                nullptr,
                error_status);
            return;
        }

        case ReferencePoint::Fit: {
            const double pct =
                gap_range.duration().to_seconds() / duration.to_seconds();
            const std::string& name = item->name();
            LinearTimeWarp*    timeWarp =
                new LinearTimeWarp(name, name + "_timeWarp", pct);
            auto&                effects = item->effects();
            std::vector<Effect*> effectList;
            for (auto& effect: effects)
                effectList.push_back(effect);
            effectList.push_back(timeWarp);
            item = new Item(name, clip_range, AnyDictionary(), effectList);
            const TimeRange time_range(
                track_time,
                gap_track_range.end_time_exclusive() - track_time);
            overwrite(item, track, time_range, true, nullptr, error_status);
            return;
        }

        case ReferencePoint::Source:
        default: {
            const TimeRange time_range(track_time, duration);
            overwrite(item, track, time_range, true, nullptr, error_status);
            return;
        }
    }
}

void
remove(
    Composition*        composition,
    RationalTime const& time,
    bool const          fill,
    Item*               fill_template,
    ErrorStatus*        error_status)
{
    auto item = dynamic_retainer_cast<Item>(
        composition->child_at_time(time, error_status));
    if (!item)
    {
        if (error_status)
            *error_status = ErrorStatus::NOT_AN_ITEM;
        return;
    }

    const int       index      = composition->index_of_child(item);
    const TimeRange item_range = item->trimmed_range();
    composition->remove_child(index);
    if (fill)
    {
        if (!fill_template)
            fill_template = new Gap(item_range);
        composition->insert_child(index, fill_template);
    }
}

}}} // namespace opentimelineio::OPENTIMELINEIO_VERSION_NS::algo
