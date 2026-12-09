#include "calibration.hpp"
#include <cmath>
#include <cstdio>
#include <cstddef>
#include <stdexcept>
TestEeprom EEPROM;
void check(bool value, const char *message) { if(!value) throw std::runtime_error(message); }
struct Legacy {
  float rate1 = 1.364f, rate2 = 1.197f;
  uint32_t magic = 0x534D4958UL;
  uint8_t count1 = 0, count2 = 0;
  PumpCalibration::HeightPoint points1[20]{}, points2[20]{};
};
void oldCurve(PumpCalibration::HeightPoint *p) {
  p[0].volumeMl = 5; p[0].steps = -100;
  p[1].volumeMl = 50; p[1].steps = -10;
}
int main() {
  static_assert(offsetof(Legacy, magic) == 8 && offsetof(Legacy, points1) == 16 && sizeof(Legacy) == 336,
                "Legacy EEPROM layout must match UNO R4");
  PumpCalibration empty; check(!empty.begin() && EEPROM.writes == 0, "empty EEPROM does not cause writes");
  for(unsigned source = 1; source <= 2; ++source) {
    EEPROM.reset(); Legacy old;
    if(source == 1) { old.count1 = 2; oldCurve(old.points1); }
    else { old.count2 = 2; oldCurve(old.points2); }
    EEPROM.put(0, old); EEPROM.writes = 0;
    PumpCalibration calibration;
    check(calibration.begin() && calibration.heightPointCount() == 2, "single legacy table preserved regardless of pump");
    check(calibration.heightPoints()[1].steps == -10 && !calibration.heightMigrationConflict(), "common height content");
    check(std::fabs(calibration.pump1MlPerSecond - 1.364f) < 0.001f &&
          std::fabs(calibration.pump2MlPerSecond - 1.197f) < 0.001f, "independent pump rates preserved");
    check(EEPROM.writes == 0, "migration must not write EEPROM at boot");
    calibration.setRate(2, 1.5f);
    PumpCalibration reloaded; check(reloaded.begin() && reloaded.heightPointCount() == 2 && reloaded.pump2MlPerSecond == 1.5f,
                                   "explicit save uses new format without losing common table");
    reloaded.clearHeight(); check(reloaded.heightPointCount() == 0 && reloaded.pump2MlPerSecond == 1.5f, "clear levels preserves pump rates");
    check(reloaded.addHeightPoint(5, -100) && reloaded.addHeightPoint(10, -90), "shared table accepts ordered samples");
    check(!reloaded.addHeightPoint(15, -110) && !reloaded.addHeightPoint(10, -80) && !reloaded.addHeightPoint(20, 5), "invalid height samples do not persist");
    reloaded.clearHeight();
    check(!reloaded.addHeightPoint(5, -1001), "height below the 1000-microstep limit rejected");
    check(reloaded.addHeightPoint(5, -1000) && reloaded.addHeightPoint(10, -700), "deep glass down to the limit accepted");
    PumpCalibration deep; check(deep.begin() && deep.heightPointCount() == 2 && deep.heightPoints()[0].steps == -1000,
                                "deep height table survives EEPROM reload");
  }
  EEPROM.reset(); Legacy both; both.count1 = both.count2 = 2; oldCurve(both.points1); oldCurve(both.points2);
  EEPROM.put(0, both); EEPROM.writes = 0;
  PumpCalibration identical; check(identical.begin() && identical.heightPointCount() == 2 && EEPROM.writes == 0, "identical legacy tables merge");
  both.points2[1].steps = -20; EEPROM.put(0, both); EEPROM.writes = 0;
  PumpCalibration conflict; check(conflict.begin() && conflict.heightMigrationConflict() && conflict.heightPointCount() == 0 && EEPROM.writes == 0,
                                "conflicting old curves are never silently selected");
  EEPROM.reset(); PumpCalibration snapshot; PumpCalibration::HeightPoint points[2]; oldCurve(points);
  check(snapshot.replace(1.25f,0,points,2)&&EEPROM.writes==1,"whole snapshot saved exactly once");
  PumpCalibration verify; check(verify.begin()&&verify.heightPointCount()==2&&verify.pump1MlPerSecond==1.25f,"whole snapshot readback");
  check(!snapshot.replace(NAN,1,points,2)&&EEPROM.writes==1,"invalid rate never writes EEPROM");
  points[1].steps=-200;
  check(!snapshot.replace(1,1,points,2)&&EEPROM.writes==1,"invalid table never writes EEPROM");
  struct V2 { float rate1=1.5f,rate2=2.5f; uint32_t magic=0x534D4932UL; uint8_t count=2; PumpCalibration::HeightPoint points[20]{}; };
  static_assert(offsetof(V2,points)==16 && sizeof(V2)==176,"v2 EEPROM layout");
  EEPROM.reset(); V2 v2; oldCurve(v2.points); EEPROM.put(0,v2); EEPROM.writes=0;
  PumpCalibration migrated; check(migrated.begin() && EEPROM.writes==0 && migrated.pump3MlPerSecond==0 && migrated.heightPointCount()==2,"v2 read without writes");
  migrated.setRate(3,3.5f);
  PumpCalibration three; check(three.begin() && three.pump1MlPerSecond==1.5f && three.pump2MlPerSecond==2.5f && three.pump3MlPerSecond==3.5f && three.heightPointCount()==2,"v3 preserves all rates and curve");
  check(three.replace(0,0,4.0f,v2.points,2),"P3-only calibration");
  PumpCalibration only3; check(only3.begin() && only3.pump3MlPerSecond==4.0f,"P3-only readback");
  unsigned writes=EEPROM.writes;
  check(!only3.replace(1,2,NAN,v2.points,2) && EEPROM.writes==writes,"invalid P3 never writes");
  puts("One common height table, independent rates, EEPROM v1/v2 migration and invalid sample checks passed.");
}
