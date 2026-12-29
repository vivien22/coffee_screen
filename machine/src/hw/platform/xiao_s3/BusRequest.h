/*
  BusRequest: the one transaction that the loop asks the task of the I2C bus for (I2cTask.cpp), and its answer.

  Everything is COPIED in, then out: the loop may have given up, and its stack be gone, when the task answers. Each request has a number: the answer of
  a request given up is refused, it can never be taken for the one of the next.

  One caller at a time (the loop). Each call is made under the lock of the task: nothing here waits. The wake-up may be lost or come twice, the caller
  looks at collect() again until its time is over.

  Pure logic: test/test_xiao_bus.cpp.
*/

#pragma once
#include <stdint.h>
#include <string.h>

class BusRequest {
  public:
    static const uint8_t LENGTH_MAX = 8;   // the dimmer writes 2 bytes, reads 1; the level sensor (DistanceI2c.h) writes 1, reads 3

    struct Job {
      uint32_t number;
      uint8_t address;
      bool isRead;
      uint8_t length;
      uint8_t data[LENGTH_MAX];
    };

    // The loop: the number of the request, 0 if it is refused (its length)
    uint32_t post(uint8_t address, bool isRead, const uint8_t *data, uint8_t length) {
      if (length == 0 || length > LENGTH_MAX) {
        return 0;
      }
      number_ = number_ == UINT32_MAX ? 1 : number_ + 1;
      job_.number = number_;
      job_.address = address;
      job_.isRead = isRead;
      job_.length = length;
      memset(job_.data, 0, sizeof(job_.data));
      if (!isRead) {
        memcpy(job_.data, data, length);
      }
      state_ = WAITING;
      return number_;
    }

    bool waiting() const { return state_ == WAITING; }

    // The task: takes the request that waits
    bool take(Job &job) {
      if (state_ != WAITING) {
        return false;
      }
      job = job_;
      state_ = RUNNING;
      return true;
    }

    // The task: the answer (data: what was read). False: nobody waits for it any more.
    bool finish(const Job &job, bool ok) {
      if (state_ != RUNNING || job.number != job_.number) {
        return false;
      }
      job_ = job;
      ok_ = ok;
      state_ = DONE;
      return true;
    }

    // The loop: true once this request is answered; data is written only for a read that succeeded
    bool collect(uint32_t number, bool &ok, uint8_t *data) {
      if (state_ != DONE || number != job_.number) {
        return false;
      }
      ok = ok_;
      if (ok_ && job_.isRead) {
        memcpy(data, job_.data, job_.length);
      }
      state_ = IDLE;
      return true;
    }

    // The loop waits no longer: a request not begun is never made, the answer of one that is being made is refused
    void giveUp() { state_ = IDLE; }

  private:
    enum State : uint8_t { IDLE, WAITING, RUNNING, DONE };
    State state_ = IDLE;
    bool ok_ = false;
    uint32_t number_ = 0;
    Job job_ = {};
};
