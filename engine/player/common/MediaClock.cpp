/**
 * Note: media clock of player
 * Date: 2026/3/17
 * Author: frank
 */

#include "MediaClock.h"

#include <chrono>
#include <cmath>

using namespace std::chrono;

MediaClock::MediaClock()
        : mSerial(0),
          bPause(true),
          mSpeed(1.0),
          mPts(0.0) {
    mLastUpdateTime = getCurrentTime();
}

void MediaClock::setClock(double pts) {
    std::lock_guard<std::mutex> lock(mLock);
    double now = getCurrentTime();
    mPts = pts;
    mLastUpdateTime = now;
}

double MediaClock::getClockLocked(double now) const {
    return bPause ? mPts : mPts + (now - mLastUpdateTime) * mSpeed;
}

double MediaClock::getClock() {
    std::lock_guard<std::mutex> lock(mLock);
    return getClockLocked(getCurrentTime());
}

void MediaClock::setClockSerial(int serial) {
    std::lock_guard<std::mutex> lck(mLock);
    mSerial = serial;
}

int MediaClock::getClockSerial() {
    std::lock_guard<std::mutex> lock(mLock);
    return mSerial;
}

void MediaClock::setSpeed(double speed) {
    std::lock_guard<std::mutex> lock(mLock);
    const double now = getCurrentTime();
    mPts = getClockLocked(now);
    mLastUpdateTime = now;
    mSpeed = speed;
}

void MediaClock::setPause(bool paused) {
    std::lock_guard<std::mutex> lock(mLock);
    const double now = getCurrentTime();
    mPts = getClockLocked(now);
    mLastUpdateTime = now;
    bPause = paused;
}

double MediaClock::getCurrentTime() {
    return static_cast<double>(duration_cast<duration<double>>(
            steady_clock::now().time_since_epoch()).count());
}
