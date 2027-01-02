// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "test.h"
#include "server/fm_value.h"
#include "server/fm_village_store.h"

#include <string>

using namespace fm_value;

class TestFmValue : public TestBase
{
public:
	TestFmValue() { TestManager::registerTestModule(this); }
	const char *getName() override { return "TestFmValue"; }
	void runTests(IGameDef *) override
	{
		TEST(testRoundTrip);
		TEST(testRejectsInvalid);
		TEST(testJobField);
		TEST(testJobCounter);
		TEST(testPickupCounter);
		TEST(testHarvestDrop);
		TEST(testResidentCarry);
		TEST(testJobFields);
		TEST(testClearRemoveJob);
		TEST(testJobCopy);
		TEST(testStockPendingSlots);
		TEST(testAppendJob);
		TEST(testAppendJobUnique);
		TEST(testGatherPriorities);
		TEST(testStockTargets);
		TEST(testCreateRecord);
		TEST(testResourceAreas);
		TEST(testRemoveJobsByField);
		TEST(testRefreshNeedPriorities);
		TEST(testResidentAndJobField);
		TEST(testAppendJobDependent);
		TEST(testDependencyLink);
		TEST(testUnlinkAndRetire);
		TEST(testAddJobPrerequisite);
		TEST(testEnqueue);
		TEST(testJobCount);
		TEST(testAddResident);
		TEST(testStockTargetMin);
		TEST(testJobFieldsList);
		TEST(testJobId);
		TEST(testClearVillageFields);
		TEST(testProjectFields);
		TEST(testMarkExhaustedQuarry);
		TEST(testReconcileCropPlant);
		TEST(testMarkSalvageAndClearPlanting);
	}

private:
	void testRoundTrip()
	{
		Value village = Value::object({
				Value::array({Value::text("version"), Value::integer(1)}),
				Value::array({Value::text("id"), Value::text("v1")}),
				Value::array({Value::text("jobs"),
						Value::array({
								Value::object({
										Value::array(
												{Value::text("id"), Value::integer(1)}),
										Value::array({Value::text("kind"),
												Value::text("gather")}),
								}),
								Value::object({
										Value::array(
												{Value::text("id"), Value::integer(2)}),
										Value::array({Value::text("expected"),
												Value::object({
														Value::array({Value::text("name"),
																Value::text(
																		"default:stone")}),
												})}),
								}),
						})}),
				Value::array({Value::text("empty"), Value::object({})}),
				Value::array({Value::text("flag"), Value::boolean(true)}),
				Value::array({Value::text("ratio"), Value::real(0.25)}),
		});
		std::string encoded;
		UASSERT(fm_value::encode(village, encoded));
		Value decoded;
		UASSERT(fm_value::decode(encoded, decoded));
		UASSERT(village.equals(decoded));

		Value member;
		UASSERT(decoded.getMember(Value::text("id"), member));
		UASSERTEQ(std::string, member.asString(), "v1");
		UASSERT(decoded.setMember(Value::text("id"), Value::text("v2")));
		UASSERT(decoded.getMember(Value::text("id"), member));
		UASSERTEQ(std::string, member.asString(), "v2");
	}

	void testJobField()
	{
		Value jobs = Value::array({
				Value::object({
						Value::array({Value::text("id"), Value::integer(1)}),
						Value::array({Value::text("kind"), Value::text("gather")}),
						Value::array({Value::text("target"),
								Value::object({
										Value::array(
												{Value::text("x"), Value::integer(3)}),
										Value::array(
												{Value::text("y"), Value::integer(4)}),
										Value::array(
												{Value::text("z"), Value::integer(5)}),
								})}),
				}),
				Value::object({
						Value::array({Value::text("id"), Value::integer(2)}),
						Value::array({Value::text("kind"), Value::text("build")}),
				}),
		});
		Value record = Value::object({
				Value::array({Value::text("version"), Value::integer(1)}),
				Value::array({Value::text("id"), Value::text("v1")}),
				Value::array({Value::text("jobs"), jobs}),
		});
		Value field;
		UASSERT(fm_village::findJobField(record, 1, "kind", field));
		UASSERTEQ(std::string, field.asString(), "gather");
		UASSERT(fm_village::findJobField(record, 1, "target", field));
		Value x;
		UASSERT(field.getMember(Value::text("x"), x));
		UASSERTEQ(std::int64_t, x.asInt(), 3);
		UASSERT(!fm_village::findJobField(record, 9, "kind", field));
	}

	void testJobCounter()
	{
		Value record = Value::object({
				Value::array({Value::text("version"), Value::integer(1)}),
				Value::array({Value::text("id"), Value::text("v1")}),
				Value::array({Value::text("jobs"),
						Value::array({
								Value::object({
										Value::array(
												{Value::text("id"), Value::integer(7)}),
										Value::array({Value::text("route_failure_count"),
												Value::integer(8)}),
								}),
						})}),
		});
		std::int64_t previous = 0, current = 0;
		UASSERT(fm_village::recordJobCounter(
				record, 7, "route_failure_count", 8, previous, current));
		UASSERTEQ(std::int64_t, previous, 8);
		UASSERTEQ(std::int64_t, current, 8);
		Value field;
		UASSERT(fm_village::findJobField(record, 7, "route_failure_count", field));
		UASSERTEQ(std::int64_t, field.asInt(), 8);
		UASSERT(!fm_village::recordJobCounter(
				record, 99, "route_failure_count", 8, previous, current));
	}

	void testPickupCounter()
	{
		Value record = Value::object({
				Value::array({Value::text("version"), Value::integer(1)}),
				Value::array({Value::text("id"), Value::text("v1")}),
				Value::array({Value::text("jobs"),
						Value::array({
								Value::object({
										Value::array(
												{Value::text("id"), Value::integer(3)}),
										Value::array({Value::text("kind"),
												Value::text("gather")}),
										Value::array({Value::text("harvest_phase"),
												Value::text("harvested")}),
										Value::array({Value::text("source_guid"),
												Value::text("g1")}),
										Value::array({Value::text("pickup_failures"),
												Value::integer(3)}),
								}),
						})}),
		});
		std::int64_t previous = 0, current = 0;
		UASSERT(fm_village::recordPickupFailure(record, 3, "g1", previous, current));
		UASSERTEQ(std::int64_t, previous, 3);
		UASSERTEQ(std::int64_t, current, 3);
		UASSERT(!fm_village::recordPickupFailure(record, 3, "other", previous, current));
		UASSERT(!fm_village::recordPickupFailure(record, 9, "g1", previous, current));
	}

	void testHarvestDrop()
	{
		Value record = Value::object({
				Value::array({Value::text("version"), Value::integer(1)}),
				Value::array({Value::text("id"), Value::text("v1")}),
				Value::array({Value::text("jobs"),
						Value::array({
								Value::object({
										Value::array(
												{Value::text("id"), Value::integer(5)}),
										Value::array({Value::text("kind"),
												Value::text("gather")}),
										Value::array({Value::text("harvest_phase"),
												Value::text("harvested")}),
										Value::array({Value::text("source_guid"),
												Value::text("g1")}),
								}),
						})}),
		});
		UASSERT(fm_village::matchesHarvestDrop(record, 5, "g1"));
		UASSERT(!fm_village::matchesHarvestDrop(record, 5, "other"));
		UASSERT(!fm_village::matchesHarvestDrop(record, 9, "g1"));
	}

	void testResidentCarry()
	{
		Value resident = Value::object({
				Value::array({Value::text("carried"), Value::text("a:wood 1")}),
				Value::array({Value::text("transfer"),
						Value::object({
								Value::array({Value::text("index"), Value::integer(2)}),
								Value::array({Value::text("kind"), Value::text("meal")}),
						})}),
		});
		Value record = Value::object({
				Value::array({Value::text("version"), Value::integer(1)}),
				Value::array({Value::text("id"), Value::text("v1")}),
				Value::array({Value::text("residents"),
						Value::object({
								Value::array({Value::text("r1"), resident}),
						})}),
		});
		Value carry;
		UASSERT(fm_village::residentCarry(record, "r1", carry));
		Value stack, transfer;
		UASSERT(carry.getMember(Value::text("stack"), stack));
		UASSERTEQ(std::string, stack.asString(), "a:wood 1");
		UASSERT(carry.getMember(Value::text("transfer"), transfer));
		Value index;
		UASSERT(transfer.getMember(Value::text("index"), index));
		UASSERTEQ(std::int64_t, index.asInt(), 2);
		UASSERT(carry.setMember(Value::text("stack"), Value::text("changed")));
		const Value *residents = record.getMemberPtr(Value::text("residents"));
		UASSERT(residents && residents->isObject());
		Value stored;
		UASSERT(residents->children()[0].children()[1].getMember(
				Value::text("carried"), stored));
		UASSERTEQ(std::string, stored.asString(), "a:wood 1");
		UASSERT(!fm_village::residentCarry(record, "missing", carry));
	}

	void testJobFields()
	{
		Value record = Value::object({
				Value::array({Value::text("version"), Value::integer(1)}),
				Value::array({Value::text("id"), Value::text("v1")}),
				Value::array({Value::text("jobs"),
						Value::array({
								Value::object({
										Value::array(
												{Value::text("id"), Value::integer(4)}),
										Value::array({Value::text("kind"),
												Value::text("plant_wheat")}),
										Value::array({Value::text("area_id"),
												Value::text("a1")}),
								}),
						})}),
		});
		Value fields;
		UASSERT(fm_village::jobFields(record, 4, {"kind", "area_id", "missing"}, fields));
		Value kind, area;
		UASSERT(fields.getMember(Value::text("kind"), kind));
		UASSERTEQ(std::string, kind.asString(), "plant_wheat");
		UASSERT(fields.getMember(Value::text("area_id"), area));
		UASSERTEQ(std::string, area.asString(), "a1");
		UASSERT(!fields.getMember(Value::text("missing"), kind));
		UASSERT(!fm_village::jobFields(record, 9, {"kind"}, fields));
	}

	void testClearRemoveJob()
	{
		Value record = Value::object({
				Value::array({Value::text("version"), Value::integer(1)}),
				Value::array({Value::text("id"), Value::text("v1")}),
				Value::array({Value::text("jobs"),
						Value::array({
								Value::object({
										Value::array(
												{Value::text("id"), Value::integer(6)}),
										Value::array({Value::text("kind"),
												Value::text("plant_wheat")}),
										Value::array({Value::text("plant_phase"),
												Value::text("prepared")}),
								}),
						})}),
		});
		UASSERT(fm_village::clearJobFields(record, 6, {"plant_phase", "resident"}));
		Value field;
		UASSERT(!fm_village::findJobField(record, 6, "plant_phase", field));
		UASSERT(fm_village::findJobField(record, 6, "kind", field));
		UASSERT(fm_village::removeJob(record, 6));
		UASSERT(!fm_village::findJobField(record, 6, "kind", field));
		UASSERT(!fm_village::removeJob(record, 6));
	}

	void testJobCopy()
	{
		Value record = Value::object({
				Value::array({Value::text("version"), Value::integer(1)}),
				Value::array({Value::text("id"), Value::text("v1")}),
				Value::array({Value::text("jobs"),
						Value::array({
								Value::object({
										Value::array(
												{Value::text("id"), Value::integer(8)}),
										Value::array({Value::text("kind"),
												Value::text("gather")}),
								}),
						})}),
		});
		Value job;
		UASSERT(fm_village::job(record, 8, job));
		Value kind;
		UASSERT(job.getMember(Value::text("kind"), kind));
		UASSERTEQ(std::string, kind.asString(), "gather");
		UASSERT(!fm_village::job(record, 9, job));
	}

	void testStockPendingSlots()
	{
		Value resident = Value::object({
				Value::array({Value::text("transfer"),
						Value::object({
								Value::array({Value::text("index"), Value::integer(2)}),
						})}),
		});
		Value process = Value::object({
				Value::array({Value::text("id"), Value::integer(1)}),
				Value::array({Value::text("kind"), Value::text("process")}),
				Value::array({Value::text("processing_phase"), Value::text("x")}),
				Value::array({Value::text("slots"),
						Value::object({
								Value::array({Value::integer(3), Value::boolean(true)}),
						})}),
				Value::array({Value::text("output_slot"),
						Value::object({
								Value::array({Value::text("index"), Value::integer(4)}),
						})}),
		});
		Value gather = Value::object({
				Value::array({Value::text("id"), Value::integer(2)}),
				Value::array({Value::text("kind"), Value::text("gather")}),
				Value::array({Value::text("sapling_reservation"),
						Value::object({
								Value::array({Value::text("index"), Value::integer(5)}),
								Value::array({Value::text("name"), Value::text("a:b")}),
								Value::array({Value::text("count"), Value::integer(2)}),
						})}),
		});
		Value operation = Value::object({
				Value::array({Value::text("phase"), Value::text("prepared")}),
				Value::array({Value::text("kind"), Value::text("shop_purchase")}),
				Value::array({Value::text("stock_changes"),
						Value::object({
								Value::array({Value::integer(6), Value::boolean(true)}),
						})}),
		});
		Value record = Value::object({
				Value::array({Value::text("version"), Value::integer(1)}),
				Value::array({Value::text("id"), Value::text("v1")}),
				Value::array({Value::text("residents"),
						Value::object({
								Value::array({Value::text("r1"), resident}),
								Value::array({Value::text("r2"), Value::object({})}),
						})}),
				Value::array({Value::text("jobs"), Value::array({process, gather})}),
				Value::array({Value::text("operations"), Value::array({operation})}),
		});
		Value locked, sapling, hard;
		UASSERT(fm_village::stockPendingSlots(record, "r2", 2, locked, sapling, hard));
		Value value;
		UASSERT(locked.getMember(Value::integer(2), value));
		UASSERT(locked.getMember(Value::integer(3), value));
		UASSERT(locked.getMember(Value::integer(4), value));
		UASSERT(locked.getMember(Value::integer(6), value));
		UASSERT(!locked.getMember(Value::integer(5), value));
		UASSERT(hard.getMember(Value::integer(2), value));
		UASSERT(!sapling.getMember(Value::integer(5), value));
		UASSERT(fm_village::stockPendingSlots(
				record, "r1", std::nullopt, locked, sapling, hard));
		UASSERT(locked.getMember(Value::integer(5), value));
		UASSERT(sapling.getMember(Value::integer(5), value));
		UASSERTEQ(std::int64_t, value.asInt(), 2);
		UASSERT(!hard.getMember(Value::integer(5), value));
	}

	void testAppendJob()
	{
		Value record = Value::object({
				Value::array({Value::text("version"), Value::integer(1)}),
				Value::array({Value::text("id"), Value::text("v1")}),
				Value::array({Value::text("jobs"), Value::array({})}),
				Value::array({Value::text("next_job"), Value::integer(5)}),
		});
		Value job = Value::object({
				Value::array({Value::text("kind"), Value::text("gather")}),
		});
		std::int64_t assigned = 0, next = 0;
		UASSERT(fm_village::appendJob(record, job, assigned, next));
		UASSERTEQ(std::int64_t, assigned, 5);
		UASSERTEQ(std::int64_t, next, 6);
		Value id, kind;
		UASSERT(fm_village::findJobField(record, 5, "id", id));
		UASSERTEQ(std::int64_t, id.asInt(), 5);
		UASSERT(fm_village::findJobField(record, 5, "kind", kind));
		UASSERTEQ(std::string, kind.asString(), "gather");
		const Value *next_value = record.getMemberPtr(Value::text("next_job"));
		UASSERT(next_value);
		UASSERTEQ(std::int64_t, next_value->asInt(), 6);
	}

	void testAppendJobUnique()
	{
		Value pos = Value::object({
				Value::array({Value::text("x"), Value::integer(1)}),
				Value::array({Value::text("y"), Value::integer(2)}),
				Value::array({Value::text("z"), Value::integer(3)}),
		});
		Value record = Value::object({
				Value::array({Value::text("version"), Value::integer(1)}),
				Value::array({Value::text("id"), Value::text("v1")}),
				Value::array({Value::text("jobs"),
						Value::array({
								Value::object({
										Value::array(
												{Value::text("id"), Value::integer(1)}),
										Value::array({Value::text("work_pos"), pos}),
								}),
						})}),
				Value::array({Value::text("next_job"), Value::integer(3)}),
		});
		Value job = Value::object({
				Value::array({Value::text("kind"), Value::text("plant_wheat")}),
				Value::array({Value::text("work_pos"), pos}),
		});
		std::int64_t assigned = 0, next = 0;
		UASSERT(!fm_village::appendJobUnique(
				record, job, "work_pos", pos, assigned, next));
		Value other = Value::object({
				Value::array({Value::text("x"), Value::integer(4)}),
				Value::array({Value::text("y"), Value::integer(2)}),
				Value::array({Value::text("z"), Value::integer(3)}),
		});
		Value job2 = Value::object({
				Value::array({Value::text("kind"), Value::text("plant_wheat")}),
				Value::array({Value::text("work_pos"), other}),
		});
		UASSERT(fm_village::appendJobUnique(
				record, job2, "work_pos", other, assigned, next));
		UASSERTEQ(std::int64_t, assigned, 3);
		UASSERTEQ(std::int64_t, next, 4);
	}

	void testGatherPriorities()
	{
		Value expected = Value::object({
				Value::array({Value::text("name"), Value::text("a:wood")}),
		});
		Value record = Value::object({
				Value::array({Value::text("version"), Value::integer(1)}),
				Value::array({Value::text("id"), Value::text("v1")}),
				Value::array({Value::text("jobs"),
						Value::array({
								Value::object({
										Value::array(
												{Value::text("id"), Value::integer(1)}),
										Value::array({Value::text("kind"),
												Value::text("gather")}),
										Value::array({Value::text("area_id"),
												Value::text("a1")}),
										Value::array({Value::text("expected"), expected}),
										Value::array({Value::text("priority"),
												Value::integer(0)}),
								}),
						})}),
		});
		Value priorities = Value::object({
				Value::array({Value::text("a:wood"), Value::integer(50)}),
				Value::array({Value::text("a:stone"), Value::integer(20)}),
		});
		bool changed = false;
		UASSERT(fm_village::updateGatherPriorities(record, "a1", priorities, changed));
		UASSERT(changed);
		Value priority;
		UASSERT(fm_village::findJobField(record, 1, "priority", priority));
		UASSERTEQ(std::int64_t, priority.asInt(), 50);
		changed = false;
		UASSERT(fm_village::updateGatherPriorities(record, "other", priorities, changed));
		UASSERT(!changed);
	}

	void testStockTargets()
	{
		Value record = Value::object({
				Value::array({Value::text("version"), Value::integer(1)}),
				Value::array({Value::text("id"), Value::text("v1")}),
		});
		Value targets = Value::object({
				Value::array({Value::text("a:wood"),
						Value::object({
								Value::array({Value::text("base"), Value::integer(1)}),
								Value::array(
										{Value::text("per_resident"), Value::integer(2)}),
						})}),
		});
		UASSERT(fm_village::setStockTargets(record, targets));
		Value stored;
		UASSERT(record.getMember(Value::text("stock_targets"), stored));
		Value target;
		UASSERT(stored.getMember(Value::text("a:wood"), target));
		Value base;
		UASSERT(target.getMember(Value::text("base"), base));
		UASSERTEQ(std::int64_t, base.asInt(), 1);
		Value invalid = Value::object({
				Value::array({Value::text("bad name"), Value::object({})}),
		});
		UASSERT(!fm_village::setStockTargets(record, invalid));
	}

	void testCreateRecord()
	{
		Value meeting = Value::object({
				Value::array({Value::text("x"), Value::integer(1)}),
				Value::array({Value::text("y"), Value::integer(2)}),
				Value::array({Value::text("z"), Value::integer(3)}),
		});
		Value stockpile = Value::object({
				Value::array({Value::text("x"), Value::integer(4)}),
				Value::array({Value::text("y"), Value::integer(5)}),
				Value::array({Value::text("z"), Value::integer(6)}),
		});
		Value record;
		UASSERT(fm_village::createRecord(record, "v1", meeting, stockpile));
		Value version, id, next_job, meeting_value, stockpile_value;
		UASSERT(record.getMember(Value::text("version"), version));
		UASSERTEQ(std::int64_t, version.asInt(), 1);
		UASSERT(record.getMember(Value::text("id"), id));
		UASSERTEQ(std::string, id.asString(), "v1");
		UASSERT(record.getMember(Value::text("next_job"), next_job));
		UASSERTEQ(std::int64_t, next_job.asInt(), 1);
		UASSERT(record.getMember(Value::text("meeting"), meeting_value));
		UASSERT(meeting_value.getMember(Value::text("x"), id));
		UASSERTEQ(std::int64_t, id.asInt(), 1);
		UASSERT(record.getMember(Value::text("stockpile"), stockpile_value));
		UASSERT(stockpile_value.getMember(Value::text("z"), id));
		UASSERTEQ(std::int64_t, id.asInt(), 6);
		UASSERT(!fm_village::createRecord(record, "bad id", meeting, stockpile));
	}

	void testResourceAreas()
	{
		Value min = Value::object({
				Value::array({Value::text("x"), Value::integer(0)}),
				Value::array({Value::text("y"), Value::integer(0)}),
				Value::array({Value::text("z"), Value::integer(0)}),
		});
		Value max = Value::object({
				Value::array({Value::text("x"), Value::integer(2)}),
				Value::array({Value::text("y"), Value::integer(2)}),
				Value::array({Value::text("z"), Value::integer(2)}),
		});
		Value area = Value::object({
				Value::array({Value::text("id"), Value::text("a1")}),
				Value::array({Value::text("kind"), Value::text("stone")}),
				Value::array({Value::text("actor"), Value::text("p")}),
				Value::array({Value::text("min"), min}),
				Value::array({Value::text("max"), max}),
		});
		Value record = Value::object({
				Value::array({Value::text("version"), Value::integer(1)}),
				Value::array({Value::text("id"), Value::text("v1")}),
		});
		UASSERT(fm_village::setResourceAreas(record, Value::array({area})));
		Value stored;
		UASSERT(record.getMember(Value::text("resource_areas"), stored));
		UASSERT(stored.isArray() && stored.children().size() == 1);
		Value id;
		UASSERT(stored.children()[0].getMember(Value::text("id"), id));
		UASSERTEQ(std::string, id.asString(), "a1");
		Value bad_max = Value::object({
				Value::array({Value::text("x"), Value::integer(40)}),
				Value::array({Value::text("y"), Value::integer(2)}),
				Value::array({Value::text("z"), Value::integer(2)}),
		});
		Value bad_area = Value::object({
				Value::array({Value::text("id"), Value::text("a2")}),
				Value::array({Value::text("kind"), Value::text("stone")}),
				Value::array({Value::text("actor"), Value::text("p")}),
				Value::array({Value::text("min"), min}),
				Value::array({Value::text("max"), bad_max}),
		});
		UASSERT(!fm_village::setResourceAreas(record, Value::array({bad_area})));
	}

	void testRemoveJobsByField()
	{
		Value record = Value::object({
				Value::array({Value::text("version"), Value::integer(1)}),
				Value::array({Value::text("id"), Value::text("v1")}),
				Value::array({Value::text("jobs"),
						Value::array({
								Value::object({
										Value::array(
												{Value::text("id"), Value::integer(1)}),
										Value::array({Value::text("gallery_plan_id"),
												Value::text("p1")}),
								}),
								Value::object({
										Value::array(
												{Value::text("id"), Value::integer(2)}),
										Value::array({Value::text("gallery_plan_id"),
												Value::text("p1")}),
										Value::array({Value::text("harvest_phase"),
												Value::text("prepared")}),
								}),
						})}),
		});
		Value removed;
		bool blocked = false;
		UASSERT(!fm_village::removeJobsByField(record, "gallery_plan_id",
				Value::text("p1"), "harvest_phase", removed, blocked));
		UASSERT(blocked);
		Value job = Value::object({
				Value::array({Value::text("id"), Value::integer(2)}),
				Value::array({Value::text("gallery_plan_id"), Value::text("p1")}),
		});
		Value *jobs = record.getMemberPtr(Value::text("jobs"));
		UASSERT(jobs && jobs->isArray());
		jobs->children()[1] = job;
		UASSERT(fm_village::removeJobsByField(record, "gallery_plan_id",
				Value::text("p1"), "harvest_phase", removed, blocked));
		UASSERT(!blocked && removed.isArray() && removed.children().size() == 2);
		UASSERT(jobs->children().empty());
	}

	void testRefreshNeedPriorities()
	{
		Value expected = Value::object({
				Value::array({Value::text("name"), Value::text("a:wood")}),
		});
		Value record = Value::object({
				Value::array({Value::text("version"), Value::integer(1)}),
				Value::array({Value::text("id"), Value::text("v1")}),
				Value::array({Value::text("jobs"),
						Value::array({
								Value::object({
										Value::array(
												{Value::text("id"), Value::integer(1)}),
										Value::array({Value::text("kind"),
												Value::text("gather")}),
										Value::array({Value::text("expected"), expected}),
										Value::array({Value::text("priority"),
												Value::integer(0)}),
								}),
								Value::object({
										Value::array(
												{Value::text("id"), Value::integer(2)}),
										Value::array({Value::text("kind"),
												Value::text("cook")}),
										Value::array({Value::text("priority"),
												Value::integer(0)}),
								}),
						})}),
		});
		Value urgency = Value::object({
				Value::array({Value::text("a:wood"), Value::integer(50)}),
				Value::array({Value::text("__food"), Value::integer(80)}),
		});
		bool changed = false;
		UASSERT(fm_village::refreshNeedPriorities(record, urgency, Value::array({}),
				Value::object({}), Value::object({}), changed));
		UASSERT(changed);
		Value priority;
		UASSERT(fm_village::findJobField(record, 1, "priority", priority));
		UASSERTEQ(std::int64_t, priority.asInt(), 50);
		UASSERT(fm_village::findJobField(record, 2, "priority", priority));
		UASSERTEQ(std::int64_t, priority.asInt(), 80);
		changed = false;
		UASSERT(fm_village::refreshNeedPriorities(record, urgency, Value::array({}),
				Value::object({}), Value::object({}), changed));
		UASSERT(!changed);
	}

	void testResidentAndJobField()
	{
		Value resident = Value::object({
				Value::array({Value::text("role"), Value::text("farmer")}),
		});
		Value record = Value::object({
				Value::array({Value::text("version"), Value::integer(1)}),
				Value::array({Value::text("id"), Value::text("v1")}),
				Value::array({Value::text("residents"),
						Value::object({
								Value::array({Value::text("r1"), resident}),
						})}),
				Value::array({Value::text("jobs"),
						Value::array({
								Value::object({
										Value::array(
												{Value::text("id"), Value::integer(1)}),
										Value::array({Value::text("kind"),
												Value::text("fetch_tool")}),
										Value::array({Value::text("tool"),
												Value::text("a:hoe")}),
								}),
						})}),
		});
		Value found;
		UASSERT(fm_village::resident(record, "r1", found));
		Value role;
		UASSERT(found.getMember(Value::text("role"), role));
		UASSERTEQ(std::string, role.asString(), "farmer");
		UASSERT(!fm_village::resident(record, "missing", found));
		UASSERT(fm_village::hasJobField(
				record, "fetch_tool", "tool", Value::text("a:hoe")));
		UASSERT(!fm_village::hasJobField(
				record, "fetch_tool", "tool", Value::text("a:axe")));
		UASSERT(!fm_village::hasJobField(record, "gather", "tool", Value::text("a:hoe")));
	}

	void testAppendJobDependent()
	{
		Value parent = Value::object({
				Value::array({Value::text("id"), Value::integer(1)}),
				Value::array({Value::text("kind"), Value::text("plant_wheat")}),
		});
		Value record = Value::object({
				Value::array({Value::text("version"), Value::integer(1)}),
				Value::array({Value::text("id"), Value::text("v1")}),
				Value::array({Value::text("jobs"), Value::array({parent})}),
				Value::array({Value::text("next_job"), Value::integer(5)}),
		});
		Value job = Value::object({
				Value::array({Value::text("kind"), Value::text("fetch_wheat_seed")}),
		});
		std::int64_t assigned = 0, next = 0;
		UASSERT(fm_village::appendJobDependent(record, job, 1, "r1", assigned, next));
		UASSERTEQ(std::int64_t, assigned, 5);
		UASSERTEQ(std::int64_t, next, 6);
		Value resident, depends, dependency;
		UASSERT(fm_village::findJobField(record, 1, "resident", resident));
		UASSERTEQ(std::string, resident.asString(), "r1");
		UASSERT(fm_village::findJobField(record, 1, "depends_on", depends));
		UASSERT(depends.isArray() && depends.children().size() == 1);
		UASSERTEQ(std::int64_t, depends.children()[0].asInt(), 5);
		Value bad_parent = Value::object({
				Value::array({Value::text("id"), Value::integer(2)}),
				Value::array({Value::text("kind"), Value::text("gather")}),
		});
		record.getMemberPtr(Value::text("jobs"))->children().push_back(bad_parent);
		UASSERT(!fm_village::appendJobDependent(record, job, 2, "r1", assigned, next));
	}

	void testDependencyLink()
	{
		Value jobs = Value::array({
				Value::object({
						Value::array({Value::text("id"), Value::integer(1)}),
						Value::array({Value::text("depends_on"),
								Value::array({Value::integer(2)})}),
				}),
				Value::object({
						Value::array({Value::text("id"), Value::integer(2)}),
						Value::array({Value::text("depends_on"),
								Value::array({Value::integer(3)})}),
				}),
				Value::object({
						Value::array({Value::text("id"), Value::integer(3)}),
				}),
		});
		Value record = Value::object({
				Value::array({Value::text("id"), Value::text("v1")}),
				Value::array({Value::text("jobs"), jobs}),
		});
		UASSERT(fm_village::dependencyLinkAllowed(record, 1, 2));
		UASSERT(fm_village::dependencyLinkAllowed(record, 1, 3));
		UASSERT(!fm_village::dependencyLinkAllowed(record, 2, 1));
		UASSERT(!fm_village::dependencyLinkAllowed(record, 3, 1));
		UASSERT(!fm_village::dependencyLinkAllowed(record, 1, 1));
		UASSERT(!fm_village::dependencyLinkAllowed(record, 1, 4));
		Value *parent = &record.getMemberPtr(Value::text("jobs"))->children()[0];
		parent->setMember(Value::text("depends_on"),
				Value::array({Value::integer(2), Value::integer(3)}));
		Value *third = &record.getMemberPtr(Value::text("jobs"))->children()[2];
		third->setMember(Value::text("depends_on"), Value::integer(1));
		UASSERT(!fm_village::dependencyLinkAllowed(record, 3, 1));

		Value malformed = Value::object({
				Value::array({Value::text("jobs"),
						Value::array({
								Value::object({
										Value::array(
												{Value::text("id"), Value::integer(1)}),
										Value::array({Value::text("depends_on"),
												Value::integer(2)}),
								}),
								Value::object({
										Value::array(
												{Value::text("id"), Value::integer(2)}),
										Value::array({Value::text("depends_on"),
												Value::integer(1)}),
								}),
						})}),
		});
		UASSERT(!fm_village::dependencyLinkAllowed(malformed, 1, 2));
	}

	void testUnlinkAndRetire()
	{
		Value jobs = Value::array({
				Value::object({
						Value::array({Value::text("id"), Value::integer(1)}),
						Value::array({Value::text("kind"), Value::text("build")}),
						Value::array({Value::text("depends_on"),
								Value::array({Value::integer(2), Value::integer(3)})}),
				}),
				Value::object({
						Value::array({Value::text("id"), Value::integer(2)}),
						Value::array({Value::text("kind"), Value::text("build")}),
						Value::array({Value::text("depends_on"),
								Value::array({Value::integer(3)})}),
				}),
				Value::object({
						Value::array({Value::text("id"), Value::integer(3)}),
						Value::array({Value::text("kind"), Value::text("build")}),
				}),
		});
		Value record = Value::object({
				Value::array({Value::text("id"), Value::text("v1")}),
				Value::array({Value::text("jobs"), jobs}),
		});
		bool changed = false;
		UASSERT(fm_village::unlinkJobPrerequisite(record, 1, 2, changed));
		UASSERT(changed);
		Value depends;
		UASSERT(fm_village::findJobField(record, 1, "depends_on", depends));
		UASSERT(depends.isArray() && depends.children().size() == 1);
		UASSERTEQ(std::int64_t, depends.children()[0].asInt(), 3);
		changed = false;
		UASSERT(fm_village::unlinkJobPrerequisite(record, 1, 2, changed));
		UASSERT(!changed);
		UASSERT(!fm_village::unlinkJobPrerequisite(record, 9, 2, changed));
		bool removed = false;
		UASSERT(!fm_village::retireJobPrerequisite(record, 3, "gather", removed));
		UASSERT(!removed);
		UASSERT(fm_village::retireJobPrerequisite(record, 3, "build", removed));
		UASSERT(removed);
		UASSERT(!fm_village::findJobField(record, 3, "kind", depends));
		UASSERT(fm_village::findJobField(record, 1, "depends_on", depends));
		UASSERT(depends.isArray() && depends.children().empty());
		UASSERT(fm_village::findJobField(record, 2, "depends_on", depends));
		UASSERT(depends.isArray() && depends.children().empty());
	}

	void testAddJobPrerequisite()
	{
		Value record = Value::object({
				Value::array({Value::text("version"), Value::integer(1)}),
				Value::array({Value::text("id"), Value::text("v1")}),
				Value::array({Value::text("next_job"), Value::integer(5)}),
				Value::array({Value::text("residents"),
						Value::object({
								Value::array({Value::text("r1"), Value::object({})}),
						})}),
				Value::array({Value::text("jobs"),
						Value::array({
								Value::object({
										Value::array(
												{Value::text("id"), Value::integer(1)}),
										Value::array({Value::text("kind"),
												Value::text("plant_wheat")}),
								}),
						})}),
		});
		Value child = Value::object({
				Value::array({Value::text("kind"), Value::text("fetch_tool")}),
				Value::array({Value::text("target"),
						Value::object({
								Value::array({Value::text("x"), Value::integer(1)}),
								Value::array({Value::text("y"), Value::integer(2)}),
								Value::array({Value::text("z"), Value::integer(3)}),
						})}),
				Value::array({Value::text("priority"), Value::integer(70)}),
		});
		std::int64_t assigned = 0;
		bool changed = false;
		std::string error;
		UASSERT(fm_village::addJobPrerequisite(
				record, child, 1, "r1", true, assigned, changed, error));
		UASSERTEQ(std::int64_t, assigned, 5);
		UASSERT(changed);
		Value depends, resident_value;
		UASSERT(fm_village::findJobField(record, 1, "depends_on", depends));
		UASSERT(depends.isArray() && depends.children().size() == 1);
		UASSERTEQ(std::int64_t, depends.children()[0].asInt(), 5);
		UASSERT(fm_village::findJobField(record, 1, "resident", resident_value));
		UASSERTEQ(std::string, resident_value.asString(), "r1");

		Value cleanup = Value::object({
				Value::array({Value::text("id"), Value::integer(6)}),
				Value::array({Value::text("kind"), Value::text("clear_water")}),
				Value::array({Value::text("tool_item"), Value::text("a:shovel")}),
				Value::array({Value::text("target"),
						Value::object({
								Value::array({Value::text("x"), Value::integer(7)}),
								Value::array({Value::text("y"), Value::integer(8)}),
								Value::array({Value::text("z"), Value::integer(9)}),
						})}),
				Value::array({Value::text("expected"),
						Value::object({
								Value::array({Value::text("name"),
										Value::text("default:water_flowing")}),
								Value::array({Value::text("param2"), Value::integer(1)}),
						})}),
		});
		record.getMemberPtr(Value::text("jobs"))->children().push_back(cleanup);
		Value cleanup_child = Value::object({
				Value::array({Value::text("kind"), Value::text("clear_water")}),
				Value::array({Value::text("tool_item"), Value::text("a:shovel")}),
				Value::array({Value::text("target"),
						Value::object({
								Value::array({Value::text("x"), Value::integer(7)}),
								Value::array({Value::text("y"), Value::integer(8)}),
								Value::array({Value::text("z"), Value::integer(9)}),
						})}),
				Value::array({Value::text("expected"),
						Value::object({
								Value::array({Value::text("name"),
										Value::text("default:water_flowing")}),
								Value::array({Value::text("param2"), Value::integer(1)}),
						})}),
				Value::array({Value::text("priority"), Value::integer(70)}),
		});
		assigned = 0;
		changed = false;
		error.clear();
		UASSERT(fm_village::addJobPrerequisite(
				record, cleanup_child, 1, "", false, assigned, changed, error));
		UASSERTEQ(std::int64_t, assigned, 6);
		UASSERT(changed);
		assigned = 0;
		changed = false;
		UASSERT(fm_village::addJobPrerequisite(
				record, cleanup_child, 1, "", false, assigned, changed, error));
		UASSERTEQ(std::int64_t, assigned, 6);
		UASSERT(!changed);

		Value invalid = Value::object({
				Value::array({Value::text("kind"), Value::text("fetch_tool")}),
				Value::array({Value::text("target"), Value::object({})}),
				Value::array({Value::text("priority"), Value::integer(101)}),
		});
		UASSERT(!fm_village::addJobPrerequisite(
				record, invalid, 1, "", false, assigned, changed, error));
	}

	void testEnqueue()
	{
		Value record = Value::object({
				Value::array({Value::text("version"), Value::integer(1)}),
				Value::array({Value::text("id"), Value::text("v1")}),
				Value::array({Value::text("next_job"), Value::integer(1)}),
				Value::array({Value::text("jobs"), Value::array({})}),
		});
		Value job = Value::object({
				Value::array({Value::text("kind"), Value::text("build")}),
				Value::array({Value::text("target"),
						Value::object({
								Value::array({Value::text("x"), Value::integer(1)}),
								Value::array({Value::text("y"), Value::integer(2)}),
								Value::array({Value::text("z"), Value::integer(3)}),
						})}),
				Value::array({Value::text("priority"), Value::integer(50)}),
				Value::array({Value::text("role"), Value::text("builder")}),
		});
		std::int64_t assigned = 0;
		std::string error;
		UASSERT(fm_village::enqueueJob(record, job, assigned, error));
		UASSERTEQ(std::int64_t, assigned, 1);
		Value next_job, stored_kind, stored_role;
		UASSERT(record.getMember(Value::text("next_job"), next_job));
		UASSERTEQ(std::int64_t, next_job.asInt(), 2);
		UASSERT(fm_village::findJobField(record, 1, "kind", stored_kind));
		UASSERTEQ(std::string, stored_kind.asString(), "build");
		UASSERT(fm_village::findJobField(record, 1, "role", stored_role));
		UASSERTEQ(std::string, stored_role.asString(), "builder");

		Value fractional = Value::object({
				Value::array({Value::text("kind"), Value::text("build")}),
				Value::array({Value::text("target"),
						Value::object({
								Value::array({Value::text("x"), Value::real(1.5)}),
								Value::array({Value::text("y"), Value::integer(2)}),
								Value::array({Value::text("z"), Value::integer(3)}),
						})}),
				Value::array({Value::text("priority"), Value::integer(50)}),
				Value::array({Value::text("role"), Value::text("builder")}),
		});
		UASSERT(!fm_village::enqueueJob(record, fractional, assigned, error));
		Value invalid_role = Value::object({
				Value::array({Value::text("kind"), Value::text("build")}),
				Value::array({Value::text("target"),
						Value::object({
								Value::array({Value::text("x"), Value::integer(1)}),
								Value::array({Value::text("y"), Value::integer(2)}),
								Value::array({Value::text("z"), Value::integer(3)}),
						})}),
				Value::array({Value::text("priority"), Value::integer(50)}),
				Value::array({Value::text("role"), Value::text("bad role")}),
		});
		UASSERT(!fm_village::enqueueJob(record, invalid_role, assigned, error));
	}

	void testJobCount()
	{
		Value jobs = Value::array({});
		jobs.children().push_back(Value::object({}));
		jobs.children().push_back(Value::object({}));
		jobs.children().push_back(Value::object({}));
		Value record = Value::object({
				Value::array({Value::text("jobs"), jobs}),
		});
		std::int64_t count = 0;
		UASSERT(fm_village::jobCount(record, count));
		UASSERTEQ(std::int64_t, count, 3);
		Value empty = Value::object({});
		UASSERT(!fm_village::jobCount(empty, count));
	}

	void testAddResident()
	{
		Value bed = Value::object({
				Value::array({Value::text("x"), Value::integer(1)}),
				Value::array({Value::text("y"), Value::integer(2)}),
				Value::array({Value::text("z"), Value::integer(3)}),
		});
		Value record = Value::object({
				Value::array({Value::text("id"), Value::text("v1")}),
				Value::array({Value::text("residents"), Value::object({})}),
		});
		std::string error;
		UASSERT(fm_village::addResident(
				record, "r1", bed, false, "builder", false, 0, error));
		Value resident;
		UASSERT(fm_village::resident(record, "r1", resident));
		UASSERT(resident.isObject());
		Value role, name, stored_bed;
		UASSERT(resident.getMember(Value::text("role"), role));
		UASSERTEQ(std::string, role.asString(), "builder");
		UASSERT(resident.getMember(Value::text("name"), name));
		UASSERT(!name.asString().empty());
		UASSERT(resident.getMember(Value::text("bed"), stored_bed));
		UASSERT(stored_bed.isObject());
		UASSERT(!fm_village::addResident(
				record, "r1", bed, false, "builder", false, 0, error));
		UASSERT(!fm_village::addResident(
				record, "r2", bed, false, "builder", false, 0, error));
		UASSERT(fm_village::addResident(
				record, "r3", Value(), true, "builder", false, 0, error));
		UASSERT(fm_village::resident(record, "r3", resident));
		UASSERT(!resident.getMember(Value::text("bed"), stored_bed) ||
				stored_bed.isNull());

		Value reserved = Value::object({
				Value::array({Value::text("id"), Value::text("v1")}),
				Value::array({Value::text("residents"), Value::object({})}),
				Value::array({Value::text("beds"),
						Value::object({
								Value::array({Value::text("b1"),
										Value::object({
												Value::array({Value::text("pos"), bed}),
										})}),
						})}),
				Value::array({Value::text("guest_bed_reservations"),
						Value::object({
								Value::array({Value::text("b1"),
										Value::object({
												Value::array({Value::text("player"),
														Value::text("p")}),
												Value::array({Value::text("id"),
														Value::integer(1)}),
												Value::array({Value::text("expires"),
														Value::integer(100)}),
										})}),
						})}),
		});
		UASSERT(!fm_village::addResident(
				reserved, "r1", bed, false, "builder", true, 50, error));
		UASSERT(fm_village::addResident(
				reserved, "r1", bed, false, "builder", true, 150, error));
	}

	void testStockTargetMin()
	{
		Value record = Value::object({
				Value::array({Value::text("id"), Value::text("v1")}),
				Value::array({Value::text("residents"),
						Value::object({
								Value::array({Value::text("r1"), Value::object({})}),
								Value::array({Value::text("r2"), Value::object({})}),
						})}),
				Value::array({Value::text("stock_targets"),
						Value::object({
								Value::array({Value::text("default:gravel"),
										Value::object({
												Value::array({Value::text("base"),
														Value::integer(1)}),
												Value::array({Value::text("per_resident"),
														Value::integer(1)}),
										})}),
						})}),
		});
		bool changed = false;
		UASSERT(fm_village::ensureStockTargetMin(record, "default:gravel", 5, changed));
		UASSERT(changed);
		Value targets, target, base;
		UASSERT(record.getMember(Value::text("stock_targets"), targets));
		UASSERT(targets.getMember(Value::text("default:gravel"), target));
		UASSERT(target.getMember(Value::text("base"), base));
		UASSERTEQ(std::int64_t, base.asInt(), 3);
		changed = false;
		UASSERT(fm_village::ensureStockTargetMin(record, "default:gravel", 5, changed));
		UASSERT(!changed);
		UASSERT(fm_village::ensureStockTargetMin(record, "default:torch", 1, changed));
		UASSERT(changed);
		UASSERT(record.getMember(Value::text("stock_targets"), targets));
		UASSERT(targets.getMember(Value::text("default:torch"), target));
		UASSERT(target.getMember(Value::text("base"), base));
		UASSERTEQ(std::int64_t, base.asInt(), 1);
		UASSERT(!fm_village::ensureStockTargetMin(record, "", 1, changed));
	}

	void testJobFieldsList()
	{
		Value jobs = Value::array({
				Value::object({
						Value::array({Value::text("id"), Value::integer(1)}),
						Value::array({Value::text("kind"), Value::text("build")}),
						Value::array({Value::text("actor"), Value::text("a")}),
				}),
				Value::object({
						Value::array({Value::text("id"), Value::integer(2)}),
						Value::array({Value::text("kind"), Value::text("process")}),
						Value::array(
								{Value::text("output"), Value::text("default:stick")}),
				}),
		});
		Value record = Value::object({
				Value::array({Value::text("jobs"), jobs}),
		});
		Value selected;
		UASSERT(fm_village::jobFieldsList(record, {"kind", "actor"}, selected));
		UASSERT(selected.isArray() && selected.children().size() == 2);
		Value id, kind, actor;
		UASSERT(selected.children()[0].getMember(Value::text("id"), id));
		UASSERTEQ(std::int64_t, id.asInt(), 1);
		UASSERT(selected.children()[0].getMember(Value::text("kind"), kind));
		UASSERTEQ(std::string, kind.asString(), "build");
		UASSERT(selected.children()[0].getMember(Value::text("actor"), actor));
		UASSERTEQ(std::string, actor.asString(), "a");
		UASSERT(selected.children()[1].getMember(Value::text("id"), id));
		UASSERTEQ(std::int64_t, id.asInt(), 2);
		UASSERT(selected.children()[1].getMember(Value::text("kind"), kind));
		UASSERTEQ(std::string, kind.asString(), "process");
		UASSERT(!selected.children()[1].getMember(Value::text("actor"), actor));

		Value object_jobs = Value::object({
				Value::array({Value::text("first"),
						Value::object({
								Value::array({Value::text("id"), Value::integer(10)}),
								Value::array({Value::text("kind"), Value::text("build")}),
						})}),
				Value::array({Value::text("second"),
						Value::object({
								Value::array({Value::text("id"), Value::integer(11)}),
								Value::array(
										{Value::text("kind"), Value::text("process")}),
						})}),
		});
		Value object_record = Value::object({
				Value::array({Value::text("jobs"), object_jobs}),
		});
		UASSERT(fm_village::jobFieldsList(object_record, {"kind"}, selected));
		UASSERT(selected.isArray() && selected.children().size() == 2);
		UASSERT(selected.children()[0].getMember(Value::text("id"), id));
		UASSERTEQ(std::int64_t, id.asInt(), 10);
		UASSERT(selected.children()[1].getMember(Value::text("id"), id));
		UASSERTEQ(std::int64_t, id.asInt(), 11);
	}

	void testMarkExhaustedQuarry()
	{
		Value min = Value::object({
				Value::array({Value::text("x"), Value::integer(1)}),
				Value::array({Value::text("y"), Value::integer(2)}),
				Value::array({Value::text("z"), Value::integer(3)}),
		});
		Value max = Value::object({
				Value::array({Value::text("x"), Value::integer(4)}),
				Value::array({Value::text("y"), Value::integer(5)}),
				Value::array({Value::text("z"), Value::integer(6)}),
		});
		Value record = Value::object({
				Value::array({Value::text("resource_areas"),
						Value::array({
								Value::object({
										Value::array({Value::text("id"),
												Value::text("quarry_1_2_3")}),
										Value::array({Value::text("kind"),
												Value::text("stone")}),
										Value::array({Value::text("min"), min}),
										Value::array({Value::text("max"), max}),
								}),
						})}),
		});
		bool added = false;
		UASSERT(fm_village::markExhaustedAutoQuarry(record, "quarry_1_2_3", added));
		UASSERT(added);
		Value exhausted, entry, stored_min;
		UASSERT(record.getMember(Value::text("exhausted_auto_quarries"), exhausted));
		UASSERT(exhausted.getMember(Value::text("quarry_1_2_3"), entry));
		UASSERT(entry.getMember(Value::text("min"), stored_min));
		UASSERT(stored_min.isObject());
		added = false;
		UASSERT(fm_village::markExhaustedAutoQuarry(record, "quarry_1_2_3", added));
		UASSERT(!added);
		UASSERT(!fm_village::markExhaustedAutoQuarry(record, "quarry_x", added));
		UASSERT(!fm_village::markExhaustedAutoQuarry(record, "not_a_quarry", added));
	}

	void testReconcileCropPlant()
	{
		Value record = Value::object({
				Value::array({Value::text("residents"),
						Value::object({
								Value::array({Value::text("r1"),
										Value::object({
												Value::array({Value::text("carried"),
														Value::text(
																"farming:seed_wheat")}),
										})}),
						})}),
				Value::array({Value::text("jobs"),
						Value::array({
								Value::object({
										Value::array(
												{Value::text("id"), Value::integer(1)}),
										Value::array({Value::text("kind"),
												Value::text("plant_crop")}),
										Value::array({Value::text("resident"),
												Value::text("r1")}),
										Value::array({Value::text("plant_phase"),
												Value::text("prepared")}),
										Value::array({Value::text("seed_before"),
												Value::text("farming:seed_wheat")}),
								}),
						})}),
		});
		UASSERT(fm_village::reconcileRegisteredCropPlant(record, 1, "retry"));
		Value phase, seed_before, resident_value;
		UASSERT(!fm_village::findJobField(record, 1, "plant_phase", phase));
		UASSERT(!fm_village::findJobField(record, 1, "seed_before", seed_before));
		UASSERT(fm_village::resident(record, "r1", resident_value));
		UASSERT(resident_value.getMember(Value::text("carried"), seed_before));
		UASSERTEQ(std::string, seed_before.asString(), "farming:seed_wheat");
		Value *jobs = record.getMemberPtr(Value::text("jobs"));
		Value *job = jobs && jobs->isArray() && jobs->children().size() == 1
							 ? &jobs->children().front()
							 : nullptr;
		UASSERT(job);
		job->setMember(Value::text("plant_phase"), Value::text("prepared"));
		job->setMember(Value::text("seed_before"), Value::text("farming:seed_wheat"));
		UASSERT(fm_village::reconcileRegisteredCropPlant(record, 1, "accept"));
		UASSERT(fm_village::findJobField(record, 1, "plant_phase", phase));
		UASSERTEQ(std::string, phase.asString(), "committed");
		UASSERT(fm_village::resident(record, "r1", resident_value));
		UASSERT(resident_value.getMember(Value::text("carried"), seed_before));
		UASSERTEQ(std::string, seed_before.asString(), "");
		UASSERT(fm_village::reconcileRegisteredCropPlant(record, 1, "ack"));
		UASSERT(!fm_village::findJobField(record, 1, "kind", phase));
		UASSERT(!fm_village::reconcileRegisteredCropPlant(record, 9, "ack"));
	}

	void testMarkSalvageAndClearPlanting()
	{
		Value retirement = Value::object({
				Value::array({Value::text("phase"), Value::text("removing")}),
				Value::array({Value::text("next_index"), Value::integer(1)}),
				Value::array({Value::text("removed"),
						Value::object({
								Value::array({Value::integer(1), Value::boolean(true)}),
						})}),
				Value::array({Value::text("received"), Value::object({})}),
		});
		Value mark_record = Value::object({
				Value::array({Value::text("perimeter_loops"),
						Value::object({
								Value::array({Value::text("loop"),
										Value::object({
												Value::array({Value::text("retirement"),
														retirement}),
										})}),
						})}),
		});
		Value receipt = Value::object({
				Value::array({Value::text("loop"), Value::text("loop")}),
				Value::array({Value::text("index"), Value::integer(1)}),
		});
		bool changed = false;
		UASSERT(fm_village::markPerimeterSalvage(mark_record, receipt, changed));
		UASSERT(changed);
		Value received;
		UASSERT(mark_record.getMemberPtr(Value::text("perimeter_loops"))
						->getMemberPtr(Value::text("loop"))
						->getMemberPtr(Value::text("retirement"))
						->getMember(Value::text("received"), received));
		Value *received_true = received.getMemberPtr(Value::integer(1));
		UASSERT(received_true && received_true->asBool());
		changed = false;
		UASSERT(fm_village::markPerimeterSalvage(mark_record, receipt, changed));
		UASSERT(!changed);

		Value stockpile = Value::object({
				Value::array({Value::text("x"), Value::integer(1)}),
				Value::array({Value::text("y"), Value::integer(2)}),
				Value::array({Value::text("z"), Value::integer(3)}),
		});
		Value jobs = Value::array({
				Value::object({
						Value::array({Value::text("id"), Value::integer(1)}),
						Value::array({Value::text("kind"), Value::text("replant")}),
						Value::array({Value::text("resident"), Value::text("r1")}),
						Value::array({Value::text("actor"), Value::text("a")}),
						Value::array(
								{Value::text("returning_seed"), Value::boolean(true)}),
						Value::array({Value::text("return_item"), Value::text("seed")}),
						Value::array(
								{Value::text("return_delivery_id"), Value::integer(2)}),
				}),
				Value::object({
						Value::array({Value::text("id"), Value::integer(2)}),
						Value::array({Value::text("kind"), Value::text("deliver")}),
						Value::array({Value::text("resident"), Value::text("r1")}),
						Value::array({Value::text("actor"), Value::text("a")}),
						Value::array(
								{Value::text("returning_seed_job"), Value::integer(1)}),
				}),
				Value::object({
						Value::array({Value::text("id"), Value::integer(3)}),
						Value::array({Value::text("kind"), Value::text("plant_crop")}),
						Value::array({Value::text("resident"), Value::text("r1")}),
						Value::array(
								{Value::text("returning_seed"), Value::boolean(true)}),
						Value::array({Value::text("return_item"), Value::text("seed")}),
						Value::array(
								{Value::text("return_delivery_id"), Value::integer(2)}),
				}),
		});
		Value clear_record = Value::object({
				Value::array({Value::text("stockpile"), stockpile}),
				Value::array({Value::text("jobs"), jobs}),
		});
		changed = false;
		UASSERT(fm_village::clearReturnedPlanting(
				clear_record, "r1", "seed", 2, true, changed));
		UASSERT(changed);
		Value target;
		UASSERT(fm_village::findJobField(clear_record, 1, "target", target));
		UASSERT(target.equals(stockpile));
		Value returning;
		UASSERT(!fm_village::findJobField(clear_record, 1, "returning_seed", returning));
		UASSERT(!fm_village::findJobField(clear_record, 3, "kind", returning));

		Value cross_record = Value::object({
				Value::array({Value::text("stockpile"), stockpile}),
				Value::array({Value::text("jobs"),
						Value::array({
								Value::object({
										Value::array(
												{Value::text("id"), Value::integer(4)}),
										Value::array({Value::text("kind"),
												Value::text("replant")}),
										Value::array({Value::text("resident"),
												Value::text("r1")}),
										Value::array(
												{Value::text("actor"), Value::text("a")}),
										Value::array({Value::text("returning_seed"),
												Value::boolean(true)}),
										Value::array({Value::text("return_item"),
												Value::text("seed")}),
								}),
								Value::object({
										Value::array(
												{Value::text("id"), Value::integer(5)}),
										Value::array({Value::text("kind"),
												Value::text("deliver")}),
										Value::array({Value::text("resident"),
												Value::text("r1")}),
										Value::array(
												{Value::text("actor"), Value::text("a")}),
								}),
						})}),
		});
		changed = false;
		UASSERT(fm_village::clearReturnedPlanting(
				cross_record, "r1", "seed", 5, true, changed));
		UASSERT(changed);
		UASSERT(fm_village::findJobField(cross_record, 4, "target", target));
		UASSERT(target.equals(stockpile));
		UASSERT(!fm_village::findJobField(cross_record, 4, "returning_seed", returning));
		UASSERT(fm_village::findJobField(cross_record, 5, "kind", returning));
	}

	void testClearVillageFields()
	{
		Value record = Value::object({
				Value::array({Value::text("a"), Value::integer(1)}),
				Value::array({Value::text("b"), Value::text("two")}),
				Value::array({Value::text("c"), Value::boolean(true)}),
		});
		bool changed = false;
		UASSERT(fm_village::clearVillageFields(record, {"a", "b", "missing"}, changed));
		UASSERT(changed);
		Value value;
		UASSERT(!record.getMember(Value::text("a"), value));
		UASSERT(!record.getMember(Value::text("b"), value));
		UASSERT(record.getMember(Value::text("c"), value));
		changed = false;
		UASSERT(fm_village::clearVillageFields(record, {"a", "b"}, changed));
		UASSERT(!changed);
	}

	void testProjectFields()
	{
		Value record = Value::object({
				Value::array({Value::text("projects"),
						Value::object({
								Value::array({Value::text("p1"),
										Value::object({
												Value::array({Value::text("complete"),
														Value::boolean(false)}),
												Value::array({Value::text("repair_scan"),
														Value::integer(1)}),
										})}),
						})}),
		});
		Value fields = Value::object({
				Value::array({Value::text("complete"), Value::boolean(true)}),
				Value::array({Value::text("next_step"), Value::integer(2)}),
		});
		bool changed = false;
		UASSERT(fm_village::setProjectFields(record, Value::text("p1"), fields, changed));
		UASSERT(changed);
		Value *project = record.getMemberPtr(Value::text("projects"))
								 ->getMemberPtr(Value::text("p1"));
		UASSERT(project);
		Value value;
		UASSERT(project->getMember(Value::text("complete"), value));
		UASSERT(value.asBool());
		UASSERT(project->getMember(Value::text("next_step"), value));
		UASSERTEQ(std::int64_t, value.asInt(), 2);
		changed = false;
		UASSERT(fm_village::clearProjectFields(
				record, Value::text("p1"), {"complete", "repair_scan"}, changed));
		UASSERT(changed);
		UASSERT(!project->getMember(Value::text("complete"), value));
		UASSERT(!project->getMember(Value::text("repair_scan"), value));
		UASSERT(!fm_village::setProjectFields(
				record, Value::text("missing"), fields, changed));
		Value empty_fields = Value::object({});
		changed = true;
		UASSERT(fm_village::setProjectFields(
				record, Value::text("p1"), empty_fields, changed));
		UASSERT(!changed);
		changed = true;
		UASSERT(fm_village::clearProjectFields(record, Value::text("p1"), {}, changed));
		UASSERT(!changed);
		Value array_record = Value::object({
				Value::array({Value::text("projects"),
						Value::array({
								Value::object({
										Value::array(
												{Value::text("id"), Value::integer(5)}),
										Value::array({Value::text("complete"),
												Value::boolean(false)}),
								}),
						})}),
		});
		UASSERT(fm_village::setProjectFields(
				array_record, Value::integer(5), fields, changed));
		UASSERT(changed);
		Value *array_project =
				&array_record.getMemberPtr(Value::text("projects"))->children()[0];
		UASSERT(array_project->getMember(Value::text("complete"), value));
		UASSERT(value.asBool());
		changed = false;
		UASSERT(!fm_village::clearProjectFields(
				array_record, Value::integer(9), {"complete"}, changed));
	}

	void testJobId()
	{
		Value jobs = Value::array({
				Value::object({
						Value::array({Value::text("id"), Value::integer(1)}),
						Value::array({Value::text("kind"), Value::text("fetch_tool")}),
						Value::array({Value::text("resident"), Value::text("r1")}),
						Value::array(
								{Value::text("tool"), Value::text("default:axe_wood")}),
				}),
				Value::object({
						Value::array({Value::text("id"), Value::integer(2)}),
						Value::array({Value::text("kind"), Value::text("fetch_tool")}),
						Value::array({Value::text("resident"), Value::text("r2")}),
						Value::array(
								{Value::text("tool"), Value::text("default:axe_wood")}),
				}),
		});
		Value record = Value::object({
				Value::array({Value::text("jobs"), jobs}),
		});
		std::int64_t found = 0;
		UASSERT(fm_village::jobId(record, "fetch_tool", "resident", Value::text("r1"),
				"tool", Value::text("default:axe_wood"), found));
		UASSERTEQ(std::int64_t, found, 1);
		UASSERT(!fm_village::jobId(record, "fetch_tool", "resident", Value::text("r3"),
				"tool", Value::text("default:axe_wood"), found));
		UASSERT(!fm_village::jobId(record, "fetch_tool", "resident", Value::text("r1"),
				"tool", Value::text("default:shovel_steel"), found));
		UASSERT(!fm_village::jobId(record, "deliver", "resident", Value::text("r1"),
				"tool", Value::text("default:axe_wood"), found));
	}

	void testRejectsInvalid()
	{
		std::string encoded;
		UASSERT(!fm_value::encode(
				Value::object({Value::array({Value::real(1.5), Value::integer(1)})}),
				encoded));
		Value decoded;
		UASSERT(!fm_value::decode("", decoded));
		UASSERT(!fm_value::decode(std::string(8, '\xff'), decoded));
	}
};

static TestFmValue g_test_instance;
