#include <ExecutionLink.h>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <iostream>
#include <vector>
using namespace smart_mixer;
using namespace smart_mixer::protocol;
#define CHECK(x) do { if (!(x)) { std::cerr << __LINE__ << ": " << #x << '\n'; std::exit(1); } } while (false)
struct Wire {
  std::deque<char> bytes;
  bool blocked = false, drop = false;
  int available() const { return static_cast<int>(bytes.size()); }
  int read() { if (bytes.empty()) return -1; const unsigned char b = bytes.front(); bytes.pop_front(); return b; }
  size_t tryWrite(const char *data, size_t length) {
    if (blocked) return 0;
    // Fragment every frame; exercise partial TX and parser across loop passes.
    const size_t n = length < 7 ? length : 7;
    if (!drop) for (size_t i = 0; i < n; ++i) bytes.push_back(data[i]);
    return n;
  }
};
std::vector<Packet> drain(Transport &transport) {
  Wire wire; std::vector<Packet> packets;
  while (!transport.idle()) transport.transmit(wire);
  Parser parser; Packet packet;
  while (wire.available()) if (parser.feed(static_cast<char>(wire.read()), 0, packet) == Result::Frame) packets.push_back(packet);
  return packets;
}
Packet command(uint32_t id, const char *name, const char *args = "", uint32_t session = 77) {
  Packet p; p.id = id; p.session = session;
  std::strcpy(p.name, name); std::strcpy(p.arguments, args); return p;
}
Packet ask(ExecutionServer &s, Transport &t, const Packet &p, uint32_t now = 0, bool limit = true) {
  s.handle(p, now, limit, t); auto replies = drain(t); CHECK(!replies.empty());
  for (const auto &r : replies) if (r.id == p.id) return r;
  CHECK(false); return Packet();
}
void open(ExecutionServer &s, Transport &t, uint32_t now = 0) {
  CHECK(ask(s, t, command(1, "HELLO", "nonce=77", 0), now).type == Type::Done);
  CHECK(ask(s, t, command(2, "OPEN", "nonce=77"), now).type == Type::Done);
}
void serverTests() {
  ExecutionServer s; Transport t;
  CHECK(ask(s,t,command(1,"HOME")).type == Type::Error);
  open(s,t);
  CHECK(!std::strcmp(ask(s,t,command(3,"MOVE","steps=-10")).arguments,"code=NOT_HOMED"));
  auto home = command(4,"HOME");
  CHECK(ask(s,t,home).type == Type::Ack);
  CHECK(ask(s,t,home).type == Type::Ack); // lost ACK retry does not restart homing
  CHECK(!std::strcmp(ask(s,t,command(4,"MOVE","steps=-10")).arguments,"code=ID_CONFLICT"));
  CHECK(!std::strcmp(ask(s,t,command(5,"MOVE","steps=-10")).arguments,"code=BUSY"));
  CHECK(s.tick(2,false,t) == 1);
  CHECK(s.tick(3,true,t) == 0); CHECK(s.motion().homed()); drain(t);
  CHECK(ask(s,t,home,4).type == Type::Done); // lost DONE recovery
  CHECK(!s.motion().busy());
  CHECK(ask(s,t,command(6,"MOVE","steps=-10"),4).type == Type::Ack);
  for(uint32_t now=5; now<=15; ++now) s.tick(now,false,t);
  CHECK(s.motion().position() == -10); CHECK(!s.motion().busy()); drain(t);
  CHECK(!std::strcmp(ask(s,t,command(7,"MOVE","steps=-1000"),16).arguments,"code=OUT_OF_RANGE"));
  CHECK(ask(s,t,command(8,"MOVE","steps=-100"),16).type == Type::Ack);
  s.tick(17,false,t); const auto pos = s.motion().position();
  CHECK(ask(s,t,command(9,"STOP"),18).type == Type::Done);
  CHECK(!s.motion().busy()); CHECK(s.tick(19,false,t)==0); CHECK(s.motion().position()==pos);
  CHECK(!std::strcmp(ask(s,t,command(10,"GET_OPERATION","id=8"),19).arguments,"op=8,state=ERROR,code=CANCELLED"));
  CHECK(ask(s,t,command(9,"STOP"),19).type == Type::Done);
  CHECK(ask(s,t,command(11,"HOME"),20).type == Type::Ack);
  for(uint32_t id=12; id<25; ++id) CHECK(ask(s,t,command(id,"MOVE","steps=-1"),20).type==Type::Error);
  CHECK(ask(s,t,command(11,"HOME"),21).type == Type::Ack); // active survives eviction
  CHECK(!std::strcmp(ask(s,t,command(4,"HOME"),22).arguments,"code=STALE_ID"));
  CHECK(!std::strcmp(ask(s,t,command(25,"GET_OPERATION","id=4"),23).arguments,"code=UNKNOWN_OPERATION"));
  s.tick(2000,false,t); CHECK(!s.motion().busy()); CHECK(!s.motion().homed()); CHECK(s.session()==0);
  CHECK(!std::strcmp(ask(s,t,command(30,"HOME"),2001).arguments,"code=WRONG_SESSION"));
  // Malformed numeric fields never register physical movement.
  open(s,t,2050);
  const char *bad[] = {"steps=+1", "steps=01", "steps=-0", "steps=42949672960", "steps=-1,extra=1"};
  uint32_t badId = 3;
  for (const char *args : bad) {
    CHECK(!std::strcmp(ask(s,t,command(badId++,"MOVE",args),2051).arguments,"code=BAD_ARGUMENTS"));
    CHECK(!s.motion().busy());
  }
  // A new token cannot replace a live session; reset rejects old OPEN/MOVE.
  CHECK(!std::strcmp(ask(s,t,command(80,"HELLO","nonce=88",0),2052).arguments,"code=BUSY"));
  ExecutionServer reset;
  CHECK(!std::strcmp(ask(reset,t,command(2,"OPEN","nonce=77"),2053).arguments,"code=WRONG_SESSION"));
  // Start another clean session for the full-queue case.
  s=ExecutionServer();
  // STOP must work with an already full ordinary TX queue.
  open(s,t,2100); CHECK(ask(s,t,command(3,"HOME"),2100).type==Type::Ack);
  for(unsigned i=0;i<4;++i) CHECK(t.enqueue(command(90+i,"PING")));
  s.handle(command(4,"STOP"),2101,false,t); CHECK(!s.motion().busy());
  auto responses=drain(t); CHECK(responses.front().id==4); CHECK(responses.front().type==Type::Done);
  // Priority must not splice bytes into an in-flight normal frame.
  Wire wire; CHECK(t.enqueue(command(90,"PING"))); t.transmit(wire);
  CHECK(t.enqueuePriority(command(91,"STOP")));
  while(!t.idle()) t.transmit(wire);
  Parser parser; Packet packet; std::vector<uint32_t> ids;
  while(wire.available()) if(parser.feed(static_cast<char>(wire.read()),0,packet)==Result::Frame) ids.push_back(packet.id);
  CHECK(ids.size()==2 && ids[0]==90 && ids[1]==91);
}
void modelTests() {
  AsyncMotion m;
  CHECK(m.startHome(0)); CHECK(m.tick(2,false)==1); m.stop("CANCELLED"); CHECK(!m.homed());
  CHECK(m.startHome(0)); m.tick(30000,false); CHECK(!std::strcmp(m.result(),"HOME_TIMEOUT"));
  CHECK(m.startHome(UINT32_MAX-3)); CHECK(m.tick(UINT32_MAX-1,false)==1);
  CHECK(m.tick(0,true)==0); CHECK(m.homed());
  CHECK(!m.startMove(-1000,1));
  for(uint32_t now=2;now<=1002;++now) m.tick(now,false);
  CHECK(m.position()==-1000); CHECK(!m.busy());
  CHECK(m.startMove(-1,1003)!=nullptr);
  CHECK(!m.startMove(10,1003)); CHECK(m.tick(1004,false)==1);
  m.tick(1005,true); CHECK(!m.homed()); CHECK(!m.busy());

  // A real switch can stay engaged for more than a 10-step command.
  AsyncMotion contact; CHECK(contact.startHome(0)); contact.tick(1,true);
  CHECK(!contact.startMove(-10,2));
  for(uint32_t now=3;now<=13;++now) contact.tick(now,true);
  CHECK(contact.position()==-10); CHECK(contact.homed()); CHECK(!contact.busy());
  CHECK(!std::strcmp(contact.result(),"OK"));
  CHECK(!contact.startMove(10,14)); CHECK(contact.tick(15,true)==0);
  CHECK(contact.position()==-10); CHECK(contact.homed()); CHECK(!contact.busy());
  CHECK(!std::strcmp(contact.result(),"LIMIT_ACTIVE"));
  CHECK(!contact.startMove(-10,16));
  for(uint32_t now=17;now<=27;++now) contact.tick(now,now<22);
  CHECK(contact.position()==-20); CHECK(contact.homed());
  CHECK(!contact.startMove(10,28));
  for(uint32_t now=29;now<=39;++now) contact.tick(now,false);
  CHECK(contact.position()==-10); CHECK(contact.homed());
  // Normal return to zero terminates successfully when the switch engages.
  CHECK(!contact.startMove(10,40)); CHECK(contact.tick(41,false)==1);
  CHECK(contact.tick(42,true)==0); CHECK(contact.position()==0);
  CHECK(contact.homed()); CHECK(!contact.busy()); CHECK(!std::strcmp(contact.result(),"OK"));
}
struct Bench {
  ExecutionClient client; ExecutionServer server;
  Transport clientTx,serverTx; Wire toServer,toClient;
  uint32_t now=0, token=100;
  int32_t physical=-50; bool forceNoLimit=false;
  int32_t releaseDistance=0; bool switchPressed=false;
  uint32_t pumpMs[3] = {};
  unsigned pumpStarts[3] = {};
  uint8_t previousPump=0;
  void step() {
    client.tick(now,++token,clientTx); clientTx.transmit(toServer);
    if (physical>=0) switchPressed=true;
    else if (physical < -releaseDistance) switchPressed=false;
    const bool limit=!forceNoLimit && switchPressed;
    serverTx.receive(toServer,now,[&](const Packet &p,uint32_t at){server.handle(p,at,limit,serverTx);});
    physical+=server.tick(now,limit,serverTx);
    const uint8_t pump=server.pump();
    if(pump) { ++pumpMs[pump-1]; if(pump!=previousPump) ++pumpStarts[pump-1]; }
    previousPump=pump;
    serverTx.transmit(toClient);
    clientTx.receive(toClient,now,[&](const Packet &p,uint32_t at){client.handle(p,at,clientTx);});
    ++now;
  }
  void run(unsigned n) { while(n--) step(); }
  void ready() { run(300); CHECK(client.ready()); }
};
void strictReplyTests() {
  ExecutionClient client; Transport tx;
  client.tick(0,77,tx); auto packets=drain(tx); CHECK(packets.size()==1);
  Packet reply=packets[0]; reply.type=Type::Done;
  std::strcpy(reply.arguments,"version=1,nonce=77,role=MOTION,features=EXEC3");
  client.handle(reply,1,tx); CHECK(!client.ready() && drain(tx).empty());
  std::strcpy(reply.arguments,"version=1,nonce=77,role=MOTION,features=EXEC6");
  client.handle(reply,1,tx); client.tick(2,78,tx); packets=drain(tx); CHECK(packets.size()==1);
  reply=packets[0]; reply.type=Type::Done; std::strcpy(reply.arguments,"mode=EXEC6");
  client.handle(reply,3,tx); client.tick(4,79,tx); packets=drain(tx); CHECK(packets.size()==1);
  reply=packets[0]; reply.type=Type::Status;
  const char *bad[]={"homed=1,limit=0,pos=4294967296,busy=0,op=0",
    "homed=01,limit=0,pos=0,busy=0,op=0", "homed=1,limit=0,pos=0,busy=0,op=1",
    "homed=1,limit=0,pos=0,busy=0,op=0,extra=1"};
  for (const char *args:bad) { std::strcpy(reply.arguments,args); client.handle(reply,5,tx); CHECK(!client.ready()); }
  std::strcpy(reply.arguments,"homed=1,limit=0,pos=-10,busy=0,op=0,pump=0,phase=IDLE,pct=0,hcal=0,enc=0,rev=0");
  client.handle(reply,6,tx); CHECK(client.ready()); CHECK(client.position()==-10);
}
void clientTests() {
  Bench b; b.ready(); CHECK(b.physical==-50); CHECK(!b.client.homed()); CHECK(!b.client.requestMove(-10));
  CHECK(b.client.requestHome()); b.run(1500); CHECK(b.physical==0); CHECK(b.client.homed());
  CHECK(b.client.requestMove(-10)); b.run(1000); CHECK(b.physical==-10); CHECK(!b.client.busy());
  // Repeat the reported scenario with mechanical switch release hysteresis.
  {
    Bench contact; contact.releaseDistance=15; contact.ready();
    CHECK(contact.client.requestHome()); contact.run(1500); CHECK(contact.client.homed());
    CHECK(contact.client.requestMove(-10)); contact.run(1500);
    CHECK(contact.physical==-10); CHECK(contact.client.homed()); CHECK(contact.client.limit());
    CHECK(!contact.client.busy());
    CHECK(contact.client.requestMove(10)); contact.run(1500);
    CHECK(contact.physical==-10); CHECK(contact.client.homed());
    CHECK(!std::strcmp(contact.client.message(),"code=LIMIT_ACTIVE"));
    CHECK(contact.client.requestMove(-10)); contact.run(1500);
    CHECK(contact.physical==-20); CHECK(contact.client.homed()); CHECK(!contact.client.limit());
    CHECK(contact.client.requestMove(10)); contact.run(1500); CHECK(contact.physical==-10);
    CHECK(contact.client.requestMove(10)); contact.run(1500); CHECK(contact.physical==0);
    CHECK(contact.client.homed()); CHECK(!contact.client.busy());
  }
  // Drop all replies around dispatch: no automatic replay of MOVE after reconnect.
  CHECK(b.client.requestMove(-10));
  for(unsigned i=0;i<300 && !b.server.motion().busy();++i) b.step();
  CHECK(b.server.motion().busy()); b.toClient.drop=true; b.run(3000);
  CHECK(b.physical==-20); b.toClient.drop=false; b.run(6000);
  CHECK(b.client.ready()); CHECK(b.physical==-20);
  // A missing DONE is resolved from the server's cached result, without replay.
  CHECK(b.client.requestMove(-10));
  for(unsigned i=0;i<300 && !b.server.motion().busy();++i) b.step();
  CHECK(b.server.motion().busy()); b.toClient.drop=true; b.run(200); b.toClient.drop=false;
  b.run(1800); CHECK(b.physical==-30); CHECK(!b.client.busy());
  // Server reset rejects the old session. Client reconnects without automatic HOME.
  b.server=ExecutionServer(); b.serverTx.clearPending(); b.run(4000);
  CHECK(b.client.ready()); CHECK(!b.client.homed()); CHECK(b.physical==-30);
  CHECK(b.client.requestHome()); b.forceNoLimit=true; b.run(100);
  b.client.requestStop(); b.run(1000); CHECK(!b.server.motion().busy()); CHECK(!b.client.busy());
  // Client reset cannot keep the old physical operation alive.
  CHECK(b.client.requestHome()); b.run(200);
  CHECK(b.server.motion().busy()); b.client=ExecutionClient(); b.clientTx.clearPending();
  b.run(2200); CHECK(!b.server.motion().busy());
  b.run(2000); CHECK(b.client.ready()); CHECK(!b.client.homed());
  // A locally blocked TX still causes the server to stop through lease expiry.
  {
    Bench blocked; blocked.ready(); blocked.forceNoLimit=true;
    CHECK(blocked.client.requestHome()); blocked.run(200);
    blocked.toServer.blocked=true; blocked.client.requestStop(); blocked.run(2500);
    CHECK(!blocked.server.motion().busy());
    const auto stopped=blocked.physical;
    blocked.toServer.blocked=false; blocked.run(6000);
    CHECK(blocked.client.ready()); CHECK(blocked.physical==stopped);
  }
  // Either broken direction terminates a long-running HOME through the lease.
  for(unsigned direction=0;direction<2;++direction) {
    Bench link; link.ready(); link.forceNoLimit=true; CHECK(link.client.requestHome()); link.run(300);
    CHECK(link.server.motion().busy());
    if(direction) link.toClient.drop=true; else link.toServer.drop=true;
    link.run(4500); CHECK(!link.server.motion().busy());
    const auto stopped=link.physical; link.toClient.drop=link.toServer.drop=false;
    link.run(6000); CHECK(link.client.ready()); CHECK(link.physical==stopped);
  }
}
ExecutionCalibration fixture() {
  ExecutionCalibration data; data.rateUlPerSecond[0]=20000; data.rateUlPerSecond[1]=10000;
  data.count=2; data.heights[0].ml=5; data.heights[0].steps=-200;
  data.heights[1].ml=50; data.heights[1].steps=-50; return data;
}
void pumpServerTests() {
  ExecutionServer s; Transport tx; open(s,tx);
  CHECK(!std::strcmp(ask(s,tx,command(3,"RUN_FOR","pump=1,duration_ms=0")).arguments,"code=BAD_ARGUMENTS"));
  CHECK(ask(s,tx,command(4,"HOME")).type==Type::Ack); s.tick(1,true,tx); drain(tx);
  CHECK(!std::strcmp(ask(s,tx,command(5,"DOSE","pump=1,volume_ul=10000"),2).arguments,"code=NOT_CALIBRATED"));
  CHECK(s.setCalibration(fixture()));
  CHECK(!std::strcmp(ask(s,tx,command(6,"GET_CALIBRATION"),2).arguments,"r1_ul_s=20000,r2_ul_s=10000,r3_ul_s=0,points=2,rev=1"));
  CHECK(!std::strcmp(ask(s,tx,command(7,"GET_HEIGHT","index=1,rev=1"),2).arguments,"index=1,volume_ul=50000,pos=-50,rev=1"));
  CHECK(ask(s,tx,command(8,"GET_HEIGHT","index=2,rev=1"),2).type==Type::Error);
  auto dose=command(9,"DOSE","pump=1,volume_ul=10000");
  CHECK(ask(s,tx,dose,2).type==Type::Ack); CHECK(s.pump()==1);
  CHECK(!s.setCalibration(fixture()));
  CHECK(ask(s,tx,dose,10).type==Type::Ack);
  CHECK(!std::strcmp(ask(s,tx,command(9,"DOSE","pump=1,volume_ul=11000"),10).arguments,"code=ID_CONFLICT"));
  s.tick(501,true,tx); CHECK(s.pump()==1);
  s.tick(502,true,tx); CHECK(s.pump()==0); drain(tx);
  CHECK(ask(s,tx,dose,503).type==Type::Done); CHECK(s.pump()==0);
  CHECK(!std::strcmp(ask(s,tx,command(10,"MIX","v1_ul=10001,v2_ul=10000,v3_ul=0,first=1,reverse=0,layered=1"),504).arguments,"code=BAD_ARGUMENTS"));
  CHECK(!std::strcmp(ask(s,tx,command(11,"MIX","v1_ul=40000,v2_ul=40000,v3_ul=0,first=1,reverse=0,layered=1"),504).arguments,"code=OUT_OF_RANGE"));
  CHECK(!std::strcmp(ask(s,tx,command(12,"RUN_FOR","pump=4,duration_ms=1000"),504).arguments,"code=BAD_ARGUMENTS"));
  CHECK(!std::strcmp(ask(s,tx,command(13,"RUN_FOR","pump=1,duration_ms=600001"),504).arguments,"code=BAD_ARGUMENTS"));
  CHECK(ask(s,tx,command(14,"RUN_FOR","pump=2,duration_ms=10000"),505).type==Type::Ack);
  CHECK(s.pump()==2); CHECK(ask(s,tx,command(15,"STOP"),506).type==Type::Done);
  CHECK(!s.busy() && s.pump()==0);
  CHECK(ask(s,tx,command(16,"RUN_FOR","pump=1,duration_ms=10000"),507).type==Type::Ack);
  s.tick(2000,true,tx); CHECK(!s.busy() && s.pump()==0);
  ExecutionServer wrap; Transport wrapTx; const uint32_t before=UINT32_MAX-100;
  open(wrap,wrapTx,before);
  CHECK(ask(wrap,wrapTx,command(3,"HOME"),before).type==Type::Ack);
  wrap.tick(before+1,true,wrapTx); drain(wrapTx);
  CHECK(ask(wrap,wrapTx,command(4,"RUN_FOR","pump=1,duration_ms=200"),UINT32_MAX-50).type==Type::Ack);
  wrap.tick(148,true,wrapTx); CHECK(wrap.pump()==1);
  wrap.tick(149,true,wrapTx); CHECK(wrap.pump()==0 && !wrap.busy());
}
void prepare(Bench &b) {
  CHECK(b.server.setCalibration(fixture())); b.ready(); CHECK(b.client.calibrationKnown());
  CHECK(b.client.rateUlPerSecond(1)==20000); CHECK(b.client.heightCount()==2);
  CHECK(b.client.requestHome()); b.run(1500); CHECK(b.client.homed());
}
void pumpClientTests() {
  Bench dose; prepare(dose);
  CHECK(dose.client.requestDose(1,10000));
  for(unsigned i=0;i<300 && !dose.server.pump();++i) dose.step();
  CHECK(dose.server.pump()==1); dose.toClient.drop=true; dose.run(600); dose.toClient.drop=false;
  dose.run(2000); CHECK(dose.pumpMs[0]==500); CHECK(dose.pumpStarts[0]==1); CHECK(!dose.client.busy());
  // Two modes, both physical pump orders; post-drink homing finishes before DONE.
  for(unsigned layered=0;layered<2;++layered) for(unsigned first=1;first<=2;++first) {
    Bench mix; prepare(mix); CHECK(mix.client.requestMix(10000,20000,static_cast<uint8_t>(first),layered!=0));
    bool lower=false, after=false; uint8_t firstSeen=0;
    for(unsigned i=0;i<6000;++i) {
      mix.step(); if(!firstSeen && mix.server.pump()) firstSeen=mix.server.pump();
      if(!std::strcmp(mix.server.operationPhase(),"LOWERING")) lower=true;
      if(!std::strcmp(mix.server.operationPhase(),"HOMING_AFTER")) after=true;
      if(after && mix.server.busy()) CHECK(mix.client.busy());
    }
    CHECK(firstSeen==first); CHECK(lower==(layered!=0)); CHECK(after);
    CHECK(mix.pumpMs[0]==500); CHECK(mix.pumpMs[1]==2000);
    CHECK(mix.pumpStarts[0]==1 && mix.pumpStarts[1]==1);
    CHECK(!mix.server.busy() && !mix.client.busy()); CHECK(mix.server.pump()==0);
    CHECK(mix.physical==0 && mix.client.homed());
  }
  // A glass whose calibrated rim is at home can keep the switch pressed
  // through the beginning of LOWERING, beyond the old arbitrary five steps.
  {
    Bench close; auto curve=fixture(); curve.heights[0].steps=-40; curve.heights[1].steps=0;
    CHECK(close.server.setCalibration(curve)); close.releaseDistance=15; close.ready();
    CHECK(close.client.requestHome()); close.run(1500);
    CHECK(close.client.requestMix(10000,20000,1,true)); close.run(5000);
    CHECK(close.pumpMs[0]==500 && close.pumpMs[1]==2000);
    CHECK(close.physical==0 && !close.client.busy());
    CHECK(!std::strcmp(close.client.message(),"code=OK") || !std::strcmp(close.client.message(),"OK"));
  }
  // Every recipe phase remains cancellable; no automatic return after STOP.
  const char *phases[]={"POSITIONING","FIRST","LOWERING","SECOND","RETURNING","HOMING_AFTER"};
  for(const char *phase:phases) {
    Bench mix; prepare(mix); CHECK(mix.client.requestMix(10000,20000,1,true));
    unsigned i=0; for(;i<6000 && std::strcmp(mix.server.operationPhase(),phase);++i) mix.step();
    CHECK(i<6000); mix.client.requestStop(); mix.run(300);
    CHECK(!mix.server.busy() && mix.server.pump()==0);
    const auto stopped=mix.physical; mix.run(1500); CHECK(mix.physical==stopped);
  }
  // A one-component drink uses only its physical pump and still homes afterwards.
  Bench single; prepare(single);
  auto oneRate=fixture(); oneRate.rateUlPerSecond[0]=0; CHECK(single.server.setCalibration(oneRate));
  CHECK(single.client.requestMix(0,10000,1,true));
  single.run(4000); CHECK(single.pumpMs[0]==0 && single.pumpMs[1]==1000);
  CHECK(single.physical==0 && !single.server.busy());
  for(unsigned direction=0;direction<2;++direction) {
    Bench broken; prepare(broken); CHECK(broken.client.requestRunFor(1,10000)); broken.run(200);
    CHECK(broken.server.pump()==1);
    if(direction) broken.toClient.drop=true; else broken.toServer.drop=true;
    broken.run(4500); CHECK(broken.server.pump()==0 && !broken.server.busy());
    const auto pumped=broken.pumpMs[0]; broken.toClient.drop=broken.toServer.drop=false;
    broken.run(6000); CHECK(broken.pumpMs[0]==pumped && broken.pumpStarts[0]==1);
    CHECK(broken.client.ready());
  }
  // Reboot either peer while pumping: reconnect never repeats the dose.
  for(unsigned peer=0;peer<2;++peer) {
    Bench reset; prepare(reset); CHECK(reset.client.requestRunFor(2,10000)); reset.run(200);
    CHECK(reset.server.pump()==2);
    if(peer) { reset.client=ExecutionClient(); reset.clientTx.clearPending(); }
    else { reset.server=ExecutionServer(); CHECK(reset.server.setCalibration(fixture())); reset.serverTx.clearPending(); }
    reset.run(5000); CHECK(reset.server.pump()==0 && !reset.server.busy());
    const auto pumped=reset.pumpMs[1]; reset.run(3000); CHECK(reset.pumpMs[1]==pumped);
    CHECK(reset.pumpStarts[1]==1 && reset.client.ready());
  }
}
struct CalibrationDisk {
  ExecutionCalibration saved; unsigned writes=0; bool fail=false;
  static bool persist(void *context,const ExecutionCalibration &next) {
    auto *disk=static_cast<CalibrationDisk *>(context); if(disk->fail) return false;
    disk->saved=next; ++disk->writes; return true;
  }
};
void calibrationTests() {
  ExecutionServer server; Transport tx; CalibrationDisk disk;
  CHECK(server.setCalibration(fixture())); server.setPersistence(CalibrationDisk::persist,&disk);
  open(server,tx); CHECK(ask(server,tx,command(3,"HOME")).type==Type::Ack);
  server.tick(1,true,tx); drain(tx);
  auto save=command(4,"SAVE_RATE","pump=1,mass_mg=40000");
  CHECK(ask(server,tx,save,2).type==Type::Done); CHECK(disk.writes==1); CHECK(server.calibration().rateUlPerSecond[0]==2000);
  CHECK(ask(server,tx,save,3).type==Type::Done); CHECK(disk.writes==1);
  CHECK(ask(server,tx,command(5,"ENCODER","enabled=1"),4).type==Type::Done);
  CHECK(server.encoderTurn(-1)); CHECK(server.tick(5,false,tx)==-1);
  CHECK(server.encoderTurn(1)); CHECK(server.tick(6,true,tx)==0);
  CHECK(ask(server,tx,command(6,"HCAL_START","pump=1"),5).type==Type::Ack);
  CHECK(disk.writes==1); server.tick(6,true,tx); CHECK(disk.writes==2); CHECK(server.calibration().count==0);
  CHECK(server.pump()==0); server.tick(7,true,tx); CHECK(server.pump()==1);
  uint32_t now=8;
  auto runUntilWait=[&]() {
    for(unsigned i=0;i<6000 && server.busy();++i,++now) {
      if(now%400==0) ask(server,tx,command(10000+now,"PING"),now,true);
      server.tick(now,true,tx); drain(tx);
    }
    CHECK(!server.busy() && server.pump()==0 && server.heightActive());
  };
  runUntilWait(); CHECK(server.encoderEnabled());
  for(unsigned i=0;i<50;++i) { CHECK(server.encoderTurn(-1)); for(unsigned j=0;j<8;++j) CHECK(server.tick(now++,false,tx)==-1); }
  CHECK(ask(server,tx,command(7,"HCAL_MARK"),now).type==Type::Ack);
  CHECK(server.calibration().count==1 && server.calibration().heights[0].steps==-400);
  CHECK(disk.writes==3); CHECK(ask(server,tx,command(7,"HCAL_MARK"),now).type==Type::Ack); CHECK(disk.writes==3);
  runUntilWait();
  for(unsigned i=0;i<10;++i) { CHECK(server.encoderTurn(1)); for(unsigned j=0;j<8;++j) CHECK(server.tick(now++,false,tx)==1); }
  disk.fail=true;
  CHECK(!strcmp(ask(server,tx,command(8,"HCAL_MARK"),now).arguments,"code=SAVE_FAILED"));
  CHECK(server.calibration().count==1 && !server.busy());
  disk.fail=false; CHECK(ask(server,tx,command(9,"HCAL_MARK"),now).type==Type::Ack);
  runUntilWait(); CHECK(server.calibration().count==2); CHECK(server.calibration().heights[1].ml==10);
  CHECK(ask(server,tx,command(10,"STOP"),now).type==Type::Done); CHECK(!server.heightActive()&&!server.encoderEnabled());
  CHECK(ask(server,tx,command(11,"HCAL_CLEAR"),now).type==Type::Done); CHECK(server.calibration().count==0);
  CHECK(ask(server,tx,command(12,"ENCODER","enabled=1"),now).type==Type::Done);
  server.tick(now+2000,true,tx); CHECK(!server.encoderEnabled());
  // STOP's elapsed time belongs to the controller, not the screen clock.
  open(server,tx,now+2100); CHECK(ask(server,tx,command(3,"RUN_FOR","pump=2,duration_ms=10000"),now+2101).type==Type::Ack);
  CHECK(!strcmp(ask(server,tx,command(4,"STOP"),now+2851).arguments,"code=OK,elapsed_ms=750,pump=2"));
}

void thirdPumpTests() {
  // Every order, both modes, every subset (including a single physical P3).
  const unsigned orders[6][3]={{1,2,3},{1,3,2},{2,1,3},{2,3,1},{3,1,2},{3,2,1}};
  for(unsigned layered=0;layered<2;++layered) for(unsigned order=0;order<6;++order) for(unsigned mask=1;mask<8;++mask) {
    Bench b; auto cal=fixture(); cal.rateUlPerSecond[2]=5000;
    CHECK(b.server.setCalibration(cal)); b.ready();
    CHECK(b.client.requestHome()); b.run(1500); CHECK(b.client.rateUlPerSecond(3)==5000);
    CHECK(b.client.requestMix(mask&1 ? 10000 : 0,mask&2 ? 15000 : 0,mask&4 ? 20000 : 0,
                              order/2+1,order%2!=0,layered!=0));
    std::vector<unsigned> seen; unsigned previous=0; int32_t previousLevel=-1000;
    for(unsigned i=0;i<10000;++i) {
      b.step(); unsigned pump=b.server.pump();
      if(pump && pump!=previous) seen.push_back(pump);
      CHECK(b.physical>=-1000 && b.physical<=0);
      if(pump && (!layered || seen.size()==1)) CHECK(b.physical==-50);
      if(pump && layered && seen.size()>1) {
        CHECK(b.physical>=previousLevel); previousLevel=b.physical;
      }
      previous=pump;
    }
    std::vector<unsigned> expected;
    for(unsigned p:orders[order]) if(mask&(1U<<(p-1))) expected.push_back(p);
    CHECK(seen==expected);
    CHECK(b.pumpMs[0]==(mask&1 ? 500U : 0U));
    CHECK(b.pumpMs[1]==(mask&2 ? 1500U : 0U));
    CHECK(b.pumpMs[2]==(mask&4 ? 4000U : 0U));
    CHECK(!b.client.busy() && !b.server.busy() && b.physical==0);
  }
  // P3 receives the same stop, lease, deduplication and reset protection as P1/P2.
  for(unsigned failure=0;failure<5;++failure) {
    Bench b; prepare(b); CHECK(b.client.requestRunFor(3,10000)); b.run(250); CHECK(b.server.pump()==3);
    if(failure==0) b.client.requestStop();
    if(failure==1) b.toServer.drop=true;
    if(failure==2) b.toClient.drop=true;
    if(failure==3) { b.client=ExecutionClient(); b.clientTx.clearPending(); }
    if(failure==4) { b.server=ExecutionServer(); b.serverTx.clearPending(); }
    b.run(5000); CHECK(!b.server.busy() && b.server.pump()==0);
    auto pumped=b.pumpMs[2]; b.toServer.drop=b.toClient.drop=false; b.run(6000);
    CHECK(b.client.ready() && b.pumpMs[2]==pumped && b.pumpStarts[2]==1);
    if(failure==0) CHECK(b.client.stoppedPump()==3 && b.client.stoppedElapsedMs()>0);
  }
  Bench dose; prepare(dose); CHECK(dose.client.requestDose(3,5000)); dose.run(1000);
  CHECK(dose.pumpMs[2]==0 && !dose.server.busy()); // P3 initially uncalibrated
  CalibrationDisk disk; dose.server.setPersistence(CalibrationDisk::persist,&disk);
  CHECK(dose.client.requestService("SAVE_RATE","pump=3,mass_mg=100000")); dose.run(2000);
  CHECK(dose.client.rateUlPerSecond(3)==5000 && disk.saved.rateUlPerSecond[2]==5000);
  CHECK(dose.client.requestDose(3,5000)); dose.run(2500); CHECK(dose.pumpMs[2]==1000);
  CHECK(dose.client.requestService("HCAL_START","pump=3")); dose.run(2500);
  CHECK(dose.server.heightActive() && !dose.server.busy() && dose.pumpMs[2]==2000);
  dose.client.requestStop(); dose.run(1000); CHECK(!dose.server.heightActive());
  // STOP in THIRD must not return the shaft or resume the recipe.
  Bench third; auto cal=fixture(); cal.rateUlPerSecond[2]=5000;
  CHECK(third.server.setCalibration(cal)); third.ready(); CHECK(third.client.requestHome()); third.run(1500);
  CHECK(third.client.requestMix(10000,10000,20000,1,false,true));
  unsigned i=0; for(;i<6000 && strcmp(third.server.operationPhase(),"THIRD");++i) third.step(); CHECK(i<6000);
  third.client.requestStop(); third.run(300); CHECK(third.server.pump()==0 && !third.server.busy());
  auto position=third.physical; third.run(2000); CHECK(third.physical==position);
}

void automaticHomeTests() {
  // Startup requires neither a display nor a UART lease, and emits no pump output.
  ExecutionServer boot; Transport tx; boot.begin(0,false);
  CHECK(boot.busy() && !strcmp(boot.operationPhase(),"BOOT_HOME"));
  CHECK(boot.tick(2,false,tx)==1 && boot.pump()==0);
  boot.tick(3,true,tx); CHECK(!boot.busy() && boot.motion().homed());
  ExecutionServer atTop; atTop.begin(0,true); CHECK(!atTop.busy() && atTop.motion().position()==0);
  // A display connecting while startup HOME runs must not cancel it in Sync.
  Bench startup; startup.physical=-900; startup.server.begin(0,false);
  startup.run(500); CHECK(startup.client.ready() && startup.server.busy());
  startup.run(2500); CHECK(startup.client.homed() && startup.physical==0 && !startup.client.busy());
  // Each independent pump operation checks the real switch, even with homed=true.
  for(unsigned type=0;type<3;++type) {
    Bench b; prepare(b); CHECK(b.client.requestMove(-100)); b.run(1500); CHECK(b.physical==-100);
    bool accepted= type==0 ? b.client.requestDose(3,10000) : type==1 ? b.client.requestRunFor(3,1000) : b.client.requestMix(10000,10000,10000,1,false,true);
    // P3 calibration is required for DOSE/MIX, so install it before dispatch.
    if(type!=1) { auto cal=fixture(); cal.rateUlPerSecond[2]=10000; CHECK(b.server.setCalibration(cal)); }
    CHECK(accepted);
    bool before=false, pumped=false;
    for(unsigned i=0;i<7000;++i) {
      b.step();
      if(!strcmp(b.server.operationPhase(),"PRE_HOME")) { before=true; CHECK(b.server.pump()==0); }
      if(b.server.pump()) { pumped=true; CHECK(b.server.motion().homed()); }
    }
    CHECK(before && pumped && !b.server.busy() && !b.client.busy());
  }
  // STOP during preparation never starts the deferred pump afterwards.
  Bench stopped; prepare(stopped); CHECK(stopped.client.requestMove(-500)); stopped.run(1500);
  CHECK(stopped.client.requestRunFor(3,10000));
  unsigned i=0; for(;i<1000 && strcmp(stopped.server.operationPhase(),"PRE_HOME");++i) stopped.step(); CHECK(i<1000);
  stopped.client.requestStop(); stopped.run(2000); CHECK(stopped.pumpMs[2]==0 && !stopped.server.busy());
  // Timeout is latched at the motion owner, survives sessions/STOP, no recipe/pump runs.
  for(unsigned mode=0;mode<3;++mode) {
    Bench b; CHECK(b.server.setCalibration(fixture()));
    if(mode==0) b.server.begin(0,false);
    b.forceNoLimit=true; b.ready();
    if(mode==1) CHECK(b.client.requestHome());
    if(mode==2) CHECK(b.client.requestRunFor(3,1000));
    b.run(32000); CHECK(b.server.maintenanceRequired() && b.client.maintenanceRequired());
    CHECK(!b.server.busy() && !b.server.motion().homed() && b.server.pump()==0);
    CHECK(!b.client.requestHome() && !b.client.requestRunFor(3,1000));
    b.client.requestStop(); b.run(1500); CHECK(b.server.maintenanceRequired());
    b.client=ExecutionClient(); b.clientTx.clearPending(); b.run(6000);
    CHECK(b.client.ready() && b.client.maintenanceRequired() && b.server.pump()==0);
  }
}
void remainingHomeFailureTests() {
  Bench height; prepare(height); CalibrationDisk disk;
  height.server.setPersistence(CalibrationDisk::persist,&disk);
  height.forceNoLimit=true;
  CHECK(height.client.requestService("HCAL_START","pump=1")); height.run(33000);
  CHECK(height.server.maintenanceRequired() && !height.server.heightActive());
  CHECK(disk.writes==0 && height.server.calibration().count==2 && height.pumpMs[0]==0);
  Bench after; prepare(after); CHECK(after.client.requestMix(10000,10000,1,true));
  unsigned i=0; for(;i<6000 && strcmp(after.server.operationPhase(),"HOMING_AFTER");++i) after.step(); CHECK(i<6000);
  after.forceNoLimit=true; after.run(33000);
  CHECK(after.server.maintenanceRequired() && after.client.maintenanceRequired());
  CHECK(after.pumpMs[0]==500 && after.pumpMs[1]==1000 && !after.server.busy());
}

void encoderControlTests() {
  Bench b; prepare(b); CalibrationDisk disk;
  b.server.setPersistence(CalibrationDisk::persist,&disk);
  CHECK(!b.server.encoderTurn(-1) && !b.server.requestHeightMark());
  CHECK(b.client.requestService("ENCODER","enabled=1")); b.run(500);
  CHECK(b.server.encoderTurn(-1)); auto before=b.physical; b.run(8); CHECK(b.physical==before-8);
  b.run(30); CHECK(b.physical==before-8); // no continuous motion after the burst
  CHECK(b.server.encoderTurn(1)); b.run(20); CHECK(b.physical==0);
  // Repeated turns remain bounded by the travel limit, partial final bursts stop there.
  for(unsigned i=0;i<200;++i) CHECK(b.server.encoderTurn(-1));
  b.run(1100); CHECK(b.physical==-1000);
  CHECK(b.server.encoderTurn(-1)); b.run(20); CHECK(b.physical==-1000);
  for(unsigned i=0;i<200;++i) CHECK(b.server.encoderTurn(1));
  b.run(1100); CHECK(b.physical==0);
  for(unsigned i=0;i<200;++i) CHECK(b.server.encoderTurn(-1));
  b.run(2); b.client.requestStop(); b.run(100);
  CHECK(b.physical>-1000); auto stopped=b.physical; b.run(100); CHECK(b.physical==stopped && !b.server.encoderEnabled());
  CHECK(b.client.requestService("HCAL_START","pump=1")); b.run(1500);
  CHECK(b.server.heightActive() && !b.server.busy() && b.server.encoderEnabled());
  const unsigned writes=disk.writes;
  CHECK(b.server.encoderTurn(-1)); CHECK(b.server.requestHeightMark());
  CHECK(!b.server.requestHeightMark() && !b.server.encoderTurn(-1));
  b.run(8); CHECK(disk.writes==writes); CHECK(b.physical==-8); // last pulse before EEPROM
  b.run(3); CHECK(disk.writes==writes+1 && b.server.calibration().heights[0].steps==-8);
  CHECK(!b.server.requestHeightMark()); // ignored while the next portion is being poured
  b.run(1500); CHECK(b.client.ready() && !b.client.busy() && b.client.heightCount()==1);
  CHECK(b.client.heights()[0].steps==-8); // local write refreshes the panel via rev
  // Reject a descending height sample without persisting or pouring.
  const auto beforeBadPoint=b.pumpMs[0];
  CHECK(b.server.encoderTurn(-1)); b.run(10); CHECK(b.server.requestHeightMark()); b.run(1000);
  CHECK(b.server.calibration().count==1 && b.pumpMs[0]==beforeBadPoint);
  CHECK(b.server.encoderTurn(1)); b.run(10);
  // Failed EEPROM save does not pour and can only be retried by a new press.
  const auto pumped=b.pumpMs[0]; disk.fail=true;
  CHECK(b.server.requestHeightMark()); b.run(1500);
  CHECK(disk.writes==writes+1 && b.pumpMs[0]==pumped && b.server.calibration().count==1);
  disk.fail=false; CHECK(b.server.requestHeightMark()); b.run(1500);
  CHECK(b.server.calibration().count==2 && b.client.heightCount()==2);
  // STOP wins over an already latched press and over queued encoder steps.
  CHECK(b.server.encoderTurn(1)); CHECK(b.server.requestHeightMark());
  auto stop=command(UINT32_MAX-1,"STOP","",b.server.session());
  ask(b.server,b.serverTx,stop,b.now,b.physical>=0); b.run(1500);
  CHECK(b.server.calibration().count==2 && !b.server.heightActive());
  CHECK(!b.server.requestHeightMark());
  // Local fill has no UART operation ID; the client still tracks busy and keeps lease alive.
  Bench slow; auto cal=fixture(); cal.rateUlPerSecond[0]=1000;
  CHECK(slow.server.setCalibration(cal)); slow.server.setPersistence(CalibrationDisk::persist,&disk);
  slow.ready(); CHECK(slow.client.requestService("HCAL_START","pump=1")); slow.run(7000);
  CHECK(slow.server.requestHeightMark()); slow.run(1500);
  CHECK(slow.server.pump()==1 && slow.client.busy() && slow.client.ready());
  slow.run(5000); CHECK(slow.client.ready() && !slow.client.busy() && slow.client.heightCount()==1);
  // Lease loss discards the queued motion/press without persisting or starting a portion.
  CHECK(slow.server.encoderTurn(-1)); CHECK(slow.server.requestHeightMark());
  auto count=slow.server.calibration().count;
  slow.server.tick(slow.now+2500,false,slow.serverTx);
  CHECK(slow.server.calibration().count==count && slow.server.pump()==0 && !slow.server.encoderEnabled());
}

void encoderLastPointTest() {
  Bench b; prepare(b); CalibrationDisk disk;
  b.server.setPersistence(CalibrationDisk::persist,&disk);
  CHECK(b.client.requestService("HCAL_START","pump=1")); b.run(1500);
  for(unsigned point=1;point<=20;++point) {
    CHECK(b.server.requestHeightMark()); b.run(700);
    CHECK(b.server.calibration().count==point);
  }
  b.run(4000); CHECK(!b.server.heightActive() && !b.server.encoderEnabled() && !b.client.busy());
  CHECK(!b.server.requestHeightMark());
  CHECK(b.pumpMs[0]==20*250 && b.client.heightCount()==20); // no 21st pour
}

int main() { modelTests(); serverTests(); strictReplyTests(); clientTests(); pumpServerTests(); pumpClientTests(); calibrationTests(); thirdPumpTests(); automaticHomeTests(); remainingHomeFailureTests(); encoderControlTests(); encoderLastPointTest(); std::cout << "Execution scenarios passed\n"; }
