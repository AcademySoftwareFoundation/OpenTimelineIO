// SPDX-License-Identifier: Apache-2.0
// Copyright Contributors to the OpenTimelineIO project

#include "utils.h"

#include <opentimelineio/clip.h>
#include <opentimelineio/composable.h>
#include <opentimelineio/composition.h>
#include <opentimelineio/gap.h>
#include <opentimelineio/item.h>
#include <opentimelineio/stack.h>
#include <opentimelineio/track.h>
#include <opentimelineio/transition.h>

#include <iostream>

using namespace OTIO_NS;

int
main(int argc, char** argv)
{
    Tests tests;

    // test a basic case of find_children
    tests.add_test("test_find_children", [] {
        SerializableObject::Retainer<Composition> comp = new Composition;
        SerializableObject::Retainer<Item>        item = new Item;

        comp->append_child(item);
        OTIO_NS::ErrorStatus err;
        auto                 result = comp->find_children<>(&err);
        assertEqual(result.size(), 1);
        assertEqual(result[0].value, item.value);
    });

    // test stack and track correctly calls find_clips from composition parent class
    tests.add_test("test_find_clips", [] {
        SerializableObject::Retainer<Stack>      stack      = new Stack();
        SerializableObject::Retainer<Track>      track      = new Track;
        SerializableObject::Retainer<Clip>       clip       = new Clip;
        SerializableObject::Retainer<Transition> transition = new Transition;

        stack->append_child(track);
        track->append_child(transition);
        track->append_child(clip);

        OTIO_NS::ErrorStatus err;
        auto                 items = stack->find_clips(&err);
        assertFalse(is_error(err));
        assertEqual(items.size(), 1);
        assertEqual(items[0].value, clip.value);

        items = track->find_clips(&err);
        assertFalse(is_error(err));
        assertEqual(items.size(), 1);
        assertEqual(items[0].value, clip.value);
    });

    tests.add_test("test_orphan_ranges_report_errors", [] {
        SerializableObject::Retainer<Clip> clip = new Clip;
        OTIO_NS::ErrorStatus               error;

        assertEqual(clip->range_in_parent(&error), TimeRange());
        assertEqual(error.outcome, OTIO_NS::ErrorStatus::NOT_A_CHILD);

        error = OTIO_NS::ErrorStatus();
        assertFalse(clip->trimmed_range_in_parent(&error).has_value());
        assertEqual(error.outcome, OTIO_NS::ErrorStatus::NOT_A_CHILD);
        assertEqual(clip->range_in_parent(), TimeRange());
        assertFalse(clip->trimmed_range_in_parent().has_value());

        SerializableObject::Retainer<Transition> transition = new Transition;
        error = OTIO_NS::ErrorStatus();
        assertFalse(transition->range_in_parent(&error).has_value());
        assertEqual(error.outcome, OTIO_NS::ErrorStatus::NOT_A_CHILD);

        error = OTIO_NS::ErrorStatus();
        assertFalse(transition->trimmed_range_in_parent(&error).has_value());
        assertEqual(error.outcome, OTIO_NS::ErrorStatus::NOT_A_CHILD);
        assertFalse(transition->range_in_parent().has_value());
        assertFalse(transition->trimmed_range_in_parent().has_value());

        SerializableObject::Retainer<Stack> stack = new Stack;
        error = OTIO_NS::ErrorStatus();
        assertEqual(stack->range_of_child(clip, &error), TimeRange());
        assertEqual(error.outcome, OTIO_NS::ErrorStatus::NOT_DESCENDED_FROM);
        assertEqual(stack->range_of_child(clip), TimeRange());
        assertFalse(stack->trimmed_range_of_child(clip).has_value());

        error = OTIO_NS::ErrorStatus();
        assertFalse(stack->trimmed_range_of_child(clip, &error).has_value());
        assertEqual(
            error.outcome,
            OTIO_NS::ErrorStatus::NOT_DESCENDED_FROM);
    });

    tests.add_test("test_trimmed_out_child", [] {
        SerializableObject::Retainer<Stack> stack  = new Stack;
        SerializableObject::Retainer<Track> track  = new Track;
        SerializableObject::Retainer<Clip>  clip_a = new Clip(
            "a",
            nullptr,
            TimeRange(RationalTime(0, 24), RationalTime(10, 24)));
        SerializableObject::Retainer<Clip> clip_b = new Clip(
            "b",
            nullptr,
            TimeRange(RationalTime(0, 24), RationalTime(10, 24)));
        track->append_child(clip_a);
        track->append_child(clip_b);
        stack->append_child(track);
        const TimeRange trim(RationalTime(0, 24), RationalTime(5, 24));

        // Trimmed out by the parent.
        track->set_source_range(trim);
        OTIO_NS::ErrorStatus error;
        assertFalse(track->trimmed_range_of_child(clip_b, &error).has_value());
        assertFalse(is_error(error));
        assertFalse(clip_b->trimmed_range_in_parent(&error).has_value());
        assertFalse(is_error(error));
        assertFalse(track->trimmed_range_of_child(clip_b).has_value());

        // Trimmed out by an ancestor.
        track->set_source_range(std::nullopt);
        stack->set_source_range(trim);
        assertFalse(stack->trimmed_range_of_child(clip_b, &error).has_value());
        assertFalse(is_error(error));

        // Not trimmed out.
        auto range = stack->trimmed_range_of_child(clip_a, &error);
        assertFalse(is_error(error));
        assertTrue(range.has_value());
        assertEqual(*range, trim);
    });

    tests.add_test("test_trimmed_range_of_nested_child", [] {
        SerializableObject::Retainer<Stack> root  = new Stack;
        SerializableObject::Retainer<Track> track = new Track;
        SerializableObject::Retainer<Stack> stack = new Stack;
        SerializableObject::Retainer<Clip>  clip  = new Clip;

        clip->set_source_range(
            TimeRange(RationalTime(100, 24), RationalTime(50, 24)));
        root->append_child(track);
        track->append_child(new Gap(RationalTime(10, 24)));
        track->append_child(stack);
        stack->append_child(clip);

        OTIO_NS::ErrorStatus err;
        auto                 range = root->trimmed_range_of_child(clip, &err);
        assertFalse(is_error(err));
        assertTrue(range.has_value());
        assertEqual(
            *range,
            TimeRange(RationalTime(10, 24), RationalTime(50, 24)));
    });

    tests.add_test("test_composable_available_image_bounds", [] {
        SerializableObject::Retainer<Gap> gap = new Gap();
        // Calling available_image_bounds with default nullptr should not crash
        auto bounds = gap->available_image_bounds();
        assertFalse(bounds.has_value());

        // Calling with explicit nullptr should not crash
        bounds = gap->available_image_bounds(nullptr);
        assertFalse(bounds.has_value());

        // Calling with valid error_status pointer sets NOT_IMPLEMENTED
        OTIO_NS::ErrorStatus err;
        bounds = gap->available_image_bounds(&err);
        assertFalse(bounds.has_value());
        assertTrue(is_error(err));
        assertEqual(err.outcome, OTIO_NS::ErrorStatus::NOT_IMPLEMENTED);

        // Also test Composable directly
        SerializableObject::Retainer<Composable> composable = new Composable();
        bounds = composable->available_image_bounds();
        assertFalse(bounds.has_value());

        bounds = composable->available_image_bounds(nullptr);
        assertFalse(bounds.has_value());

        OTIO_NS::ErrorStatus comp_err;
        bounds = composable->available_image_bounds(&comp_err);
        assertFalse(bounds.has_value());
        assertTrue(is_error(comp_err));
        assertEqual(comp_err.outcome, OTIO_NS::ErrorStatus::NOT_IMPLEMENTED);
    });

    tests.run(argc, argv);
    return 0;
}
