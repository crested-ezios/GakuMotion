#pragma once
#include "GkPhotographyEnsembleProbe.hpp"

static void TestPhotographyEnsembleProbe()
{
    using namespace GakuMotion::photography_ensemble_probe;
    BeginTest("bounded read-only Photography ensemble evidence");
    ExtraActorEvidence extra;
    ExtraActorSample sample{};
    sample.actor=101; sample.root=201; sample.hips=301; sample.rootParent=401; sample.hipsParent=501;
    sample.owner=601; sample.scene=701; sample.instance=801; sample.token=901; sample.epoch=1; sample.frame=10;
    sample.rootPose.available=true; sample.rootPose.rotation.w=1.0f;
    Check(!extra.Observe(sample), "first observation cannot request formation admission");
    Check(!extra.Eligible(sample), "an extra actor needs more than one callback observation");
    ++sample.frame;
    Check(extra.Observe(sample) && !extra.Observe(sample), "only the stability edge admits a late actor");
    ++sample.frame;
    Check(!extra.Observe(sample), "steady callbacks do not request repeated formation updates");
    Check(extra.Eligible(sample), "consecutive matching callbacks certify the extra actor identity");
    auto changed = sample; changed.instance++;
    Check(!extra.Eligible(changed), "reused addresses do not inherit an extra actor's evidence");
    changed = sample; changed.epoch++;
    Check(!extra.Eligible(changed), "a changed roster epoch invalidates extra actor evidence");
    changed = sample; changed.hipsParent++;
    Check(!extra.Eligible(changed), "a changed rig hierarchy invalidates extra actor evidence");
    changed = sample; changed.frame += 2;
    Check(!extra.Eligible(changed), "stale callbacks do not authorize an extra actor");
    extra.Reset();
    Check(!extra.Eligible(sample), "scene reset clears extra actor evidence");
    Session session; Frame f; f.number=1;f.owner=10;f.scene=20;f.layout=30;f.capacity=3;f.available=true;
    for(unsigned i=0;i<3;++i)
    {
        auto& s=f.slots[i];s.actor=100+i;s.actorRoot=200+i;s.hips=300+i;s.instanceId=400+int(i);
        s.identityAvailable=s.built=s.rosterMatched=true;s.callbacks=1;
        s.actorPose.available=s.beforePose.available=s.appliedPose.available=true;
        s.actorPose.position={float(i),0,0};s.beforePose.position={float(i),1,0};s.appliedPose=s.beforePose;
    }
    auto e=session.Observe(f);
    Check(e.snapshotAvailable&&e.populatedSlots==3&&!e.crossFrameAvailable&&!e.visualVerified,
        "one three-slot observation supplies identities but cannot verify cross-frame or visuals");
    ++f.number;e=session.Observe(f);
    Check(e.crossFrameAvailable&&e.matchingSlots==3&&e.stableActorRoots==3&&e.appliedComparisonAvailable&&
        !e.changedHipsAfterApply&&e.readyForInjection&&!e.visualVerified,
        "successive matching slots and callbacks permit injection evidence without certifying rendering");
    ++f.number;f.slots[1].beforePose.position.x+=.1f;e=session.Observe(f);
    Check(e.changedHipsAfterApply==1&&e.stableActorRoots==3&&e.readyForInjection,
        "ordinary early-frame Hips animation is evidence, separate from the stable actor-layout injection gate");
    ++f.number;f.slots[1].instanceId+=1000;e=session.Observe(f);
    Check(e.matchingSlots==2,"reused native address with a new Unity instance cannot inherit old-slot evidence");
    ++f.number;f.layout+=1;e=session.Observe(f);
    Check(!e.crossFrameAvailable&&!e.appliedComparisonAvailable,"changing layout invalidates cross-frame comparisons");
    ++f.number;f.slots[0].hipsParent=999;e=session.Observe(f);
    Check(!e.readyForInjection&&e.matchingSlots==2,"reparenting Hips invalidates readiness before another pose write");
    ++f.number;f.slots[0].rosterMatched=false;e=session.Observe(f);
    Check(!e.readyForInjection,"native slots absent from the fresh actor registry cannot authorize injection");
    ++f.number;f.slots[0].rosterMatched=true;f.slots[2]={};e=session.Observe(f);
    ++f.number;e=session.Observe(f);
    Check(e.readyForInjection&&e.populatedSlots==2,"two built slots can be ready while the third capacity slot is empty");
    ++f.number;f.slots[1]={};e=session.Observe(f);
    ++f.number;e=session.Observe(f);
    Check(e.readyForInjection&&e.populatedSlots==1,
        "a single built actor can establish the same gate for gradual one-to-two-to-three testing");
    ReadinessLatch latch;
    Check(latch.Observe(f,e),"successful initial cross-frame evidence latches readiness");
    ++f.number;f.slots[0].callbacks=0;Evidence duringCapture;
    Check(latch.Observe(f,duringCapture),"capture suspension may suppress actor callbacks without discarding a stable certified identity");
    bool stayedReady=true;
    for(int i=0;i<10;++i){++f.number;f.slots[0].actorPose.position.x+=.00003f;stayedReady&=latch.Observe(f,duringCapture,false);}
    Check(!stayedReady&&!latch.Validate(f),"the certified root pivot does not drift with sub-threshold changes from successive frames");
    ++f.number;f.capacity=4;e=session.Observe(f);
    Check(!e.snapshotAvailable,"capacity beyond the explicit supported three-slot bound is unavailable");
    f.capacity=3;
    for(unsigned i=0;i<FrameBudget+20;++i){++f.number;e=session.Observe(f);}
    Check(session.Exhausted()&&e.frames==FrameBudget,"a probe session has a hard physical-frame budget");
    session.Reset();++f.number;e=session.Observe(f);
    Check(e.frames==1&&!e.crossFrameAvailable,"explicit restart clears all previous evidence");

    session.Reset();
    Frame unavailable;
    for(unsigned i=0;i<FrameBudget+20;++i){unavailable.number=i+1;unavailable.available=false;e=session.Observe(unavailable);}
    Check(!session.Exhausted()&&e.frames==0,"unavailable scene-load frames do not consume ensemble probe budget");
    Frame available = f; available.number = FrameBudget + 100; available.available = true;
    e = session.Observe(available);
    Check(e.frames==1&&e.snapshotAvailable,"first available frame starts at budget count 1 after load");

    // Missing-snapshot exhaustion: prolonged unavailability eventually exhausts the session.
    session.Reset();
    for (unsigned i = 0; i < MissingSnapshotBudget; ++i)
    {
        unavailable.number = i + 1;
        unavailable.available = false;
        e = session.Observe(unavailable);
    }
    Check(session.Exhausted() && session.Frames() == 0 && session.MissingFrames() == MissingSnapshotBudget,
        "missing snapshots exhaust the probe session after MissingSnapshotBudget frames");
    available.number = MissingSnapshotBudget + 1;
    e = session.Observe(available);
    Check(!e.snapshotAvailable && e.frames == 0,
        "exhausted missing-snapshot session does not observe further frames");
    session.Reset();
    e = session.Observe(available);
    Check(!session.Exhausted() && e.frames == 1 && e.snapshotAvailable,
        "explicit reset clears missing-snapshot exhaustion");

    // LogGate throttling: only log meaningful transitions/anomalies within budget,
    // never every playback frame (changedHipsAfterApply) or repeated missing snapshots,
    // and only log slots when snapshotAvailable is true.
    LogGate gate;
    Frame miss{}; miss.number = 1; miss.available = false;
    Evidence missEv = Session::Compare({}, miss);
    auto d = gate.Evaluate(miss, missEv, false, true);
    Check(d.logProbe && !d.logSlots,
        "initial missing-snapshot frame logs probe state once without slot spam");
    for (uint64_t n = 2; n <= 10; ++n)
    {
        miss.number = n;
        missEv = Session::Compare({}, miss);
        d = gate.Evaluate(miss, missEv, false, true);
        Check(!d.logProbe && !d.logSlots,
            "repeated missing-snapshot frames are throttled by LogGate");
    }

    Frame prev{}; Frame cur{};
    cur.number = 11; cur.owner = 10; cur.scene = 20; cur.layout = 30; cur.capacity = 3; cur.available = true;
    for (unsigned i = 0; i < 3; ++i)
    {
        auto& s = cur.slots[i];
        s.actor = 100 + i; s.actorRoot = 200 + i; s.hips = 300 + i; s.instanceId = 400 + int(i);
        s.identityAvailable = s.built = s.rosterMatched = true; s.callbacks = 1;
        s.actorPose.available = s.beforePose.available = s.appliedPose.available = true;
        s.actorPose.position = {float(i), 0, 0}; s.beforePose.position = {float(i), 1, 0}; s.appliedPose = s.beforePose;
    }
    Evidence ev1 = Session::Compare(prev, cur);
    d = gate.Evaluate(cur, ev1, false, true);
    Check(d.logProbe && d.logSlots,
        "transition to available snapshot logs both probe and slots");

    prev = cur; ++cur.number;
    Evidence ev2 = Session::Compare(prev, cur);
    d = gate.Evaluate(cur, ev2, true, true);
    Check(d.logProbe && d.logSlots,
        "transition to cross-frame readiness logs both probe and slots");

    for (int i = 0; i < 10; ++i)
    {
        prev = cur; ++cur.number;
        cur.slots[0].beforePose.position.x += 0.05f;
        cur.slots[1].callbacks += 1;
        Evidence playEv = Session::Compare(prev, cur);
        Check(playEv.changedHipsAfterApply > 0, "playback fixture advances hips pose");
        d = gate.Evaluate(cur, playEv, true, true);
        Check(!d.logProbe && !d.logSlots,
            "steady playback with changedHipsAfterApply and advancing callbacks does not spam logs");
    }

    prev = cur; ++cur.number;
    cur.slots[0].rosterMatched = false;
    Evidence anomalyEv = Session::Compare(prev, cur);
    d = gate.Evaluate(cur, anomalyEv, false, true);
    Check(d.logProbe && d.logSlots,
        "anomaly transition (readiness loss / roster mismatch) logs immediately");
    prev = cur; ++cur.number;
    Evidence repeatAnomaly = Session::Compare(prev, cur);
    d = gate.Evaluate(cur, repeatAnomaly, false, true);
    Check(!d.logProbe && !d.logSlots,
        "persistent unchanged anomaly does not spam subsequent frames");

    cur.slots[0].rosterMatched = true; ++cur.number;
    Evidence outOfBudgetEv = Session::Compare(prev, cur);
    d = gate.Evaluate(cur, outOfBudgetEv, true, false);
    Check(!d.logProbe && !d.logSlots,
        "LogGate suppresses even state transitions once log budget is exhausted");

    gate.Reset();
    d = gate.Evaluate(cur, outOfBudgetEv, true, true);
    Check(d.logProbe && d.logSlots,
        "LogGate reset allows logging again on a new session");
}
