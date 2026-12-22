// Windows first-launch builds only. Jobs share processes but never LLVM
// contexts. Link order and the original 128-entry optimization units are fixed.
import {spawn} from "node:child_process";
import {createHash} from "node:crypto";
import fs from "node:fs/promises";
import path from "node:path";
import os from "node:os";
import {createInterface} from "node:readline";

// Only the staged startup queue has been profiled with the extra worker.
// Leave a logical processor free and budget at least 1 GiB per worker.
export function firstLaunchWorkers({staged, background, threads, freeBytes}) {
  const cap = staged && !background ? 13 : 12;
  return Math.max(1, Math.min(cap, threads - 1, Math.floor(freeBytes / 2 ** 30)));
}

// Global 3.7.1 cold-build timings. These are scheduling hints only.
const heavy = {
  unity:[259,308,532,507,300,515,521,520,262,257,258,529,516,261,256,514,528,513,509,301,522,250,226,307],
  il2cpp:[1146,3269,2785,1366,2584,1283,2227,4000,1345,3842,1352,2564,2710,1793,2719,1136,3013,1137,3519,2784],
};

// Only split the very expensive IL2CPP lifts. Verify the reassembled object
// against the original Windows compiler. A changed optimizer or a different
// layout automatically falls back to lifting all entries together.
const split = {
  1146:[109,"6660e83b718b97c45812349d937952df6f6200028a59fb506abacdbc86e619ea"],
  3269:[73,"9e8913a7dc206f6699221d440a0e641b30da374ec6d2b1473923e4ae50ea7043"],
  2785:[26,"a735ed8d748294a747c620a9056a0a63f993943977c972b80701b2466130fb14"],
  1366:[70,"2b4b974f992ee7aa11c6cfaf2857aba14a3b997ba0f5da6c19be13c949f56bdd"],
};

export function schedule(name, count, workers) {
  const first = new Set((heavy[name] ?? []).filter(i => i < count));
  const priority = [...first];
  let next = 0;
  return lane => {
    while (first.has(next)) ++next;
    if (priority.length && (lane < Math.ceil(workers / 4) || next >= count)) return priority.shift();
    return next++;
  };
}

class Worker {
  constructor(program, cwd) {
    const child = this.child = spawn(program, ["--worker"], {cwd, windowsHide:true, stdio:"pipe"});
    this.log = "";
    this.lines = createInterface({input:child.stdout})[Symbol.asyncIterator]();
    child.stderr.on("data", chunk => { this.log = (this.log + chunk).slice(-4000); });
    const failed = error => { this.log += error.message; child.kill(); };
    child.on("error", failed);
    child.stdin.on("error", failed);
  }
  async run(args) {
    if (args.some(arg => /[\t\r\n]/.test(arg))) throw Error("Invalid worker argument");
    this.child.stdin.write(args.join("\t") + "\n");
    for (;;) {
      const {value, done} = await this.lines.next();
      if (done) throw Error("Windows compiler worker exited. " + this.log);
      if (value === "worker-result 0") return;
      if (value.startsWith("worker-result ")) throw Error(value + " " + this.log);
    }
  }
}

export class WorkerPool {
  constructor(tools, workers, region, log) {
    this.tools = tools;
    this.workers = workers;
    this.global = region === "global";
    this.log = log;
    this.pending = [];
    this.idle = [];
    this.live = new Set();
    this.running = this.large = this.started = this.completed = 0;
    this.stop = () => {
      for (const worker of this.live) worker.child.kill();
    };
    process.once("exit", this.stop);
  }

  close() {
    process.off("exit", this.stop);
    this.closed = true;
    for (const job of this.pending.splice(0)) job.reject(Error("Compiler stopped"));
    this.stop();
  }

  submit(large, run) {
    return new Promise((resolve, reject) => {
      if (this.closed) return reject(Error("Compiler stopped"));
      this.pending.push({large, run, resolve, reject});
      this.dispatch();
    });
  }

  dispatch() {
    while (!this.closed && this.running < this.workers && this.pending.length) {
      // Reserve space for ordinary jobs while the biggest LLVM modules are
      // resident. This limit applies to both libraries and split jobs together.
      const i = this.pending.findIndex(job => !job.large || this.large < Math.ceil(this.workers / 2));
      if (i < 0) break;
      const job = this.pending.splice(i, 1)[0];
      ++this.running;
      if (job.large) ++this.large;
      job.run().then(job.resolve, job.reject).finally(() => {
        --this.running;
        if (job.large) --this.large;
        this.dispatch();
      });
    }
  }

  async request(job, action, dir, parts = 0) {
    const large = this.global && heavy[job.name]?.includes(job.index);
    return this.submit(large, async () => {
      let worker = this.idle.pop();
      if (!worker) {
        worker = new Worker(this.tools.program("lift"), this.tools.scratch);
        this.live.add(worker);
        if (this.background && worker.child.pid)
          os.setPriority(worker.child.pid, os.constants.priority.PRIORITY_LOW);
        ++this.started;
      }
      try {
        await worker.run([action,dir,job.semanticsDir,job.image,job.address,job.heads,job.optimization,parts]);
        this.idle.push(worker);
        ++this.completed;
      } catch (error) {
        worker.child.kill();
        this.live.delete(worker);
        throw error;
      }
    });
  }

  async shard(job) {
    const {name, index, work, entries, orderSlots} = job;
    const original = () => this.submit(false, () => this.tools.shard(job));
    // The Unity vector trace requires its existing textual IR edit.
    if (orderSlots) return original();
    const object = path.join(work, "shard.o");
    const parts = this.global && name === "il2cpp" && this.workers > 1 && split[index];
    try {
      if (parts) {
        const [cut, expected] = parts;
        const lines = (await fs.readFile(entries, "utf8")).trim().split("\n");
        const results = await Promise.allSettled([lines.slice(0,cut),lines.slice(cut)].map(async (list,i) => {
          const dir = path.join(work,"part" + i);
          await fs.mkdir(dir);
          await fs.writeFile(path.join(dir,"entries"),list.join("\n") + "\n");
          await this.request(job,"lift",dir);
        }));
        for (const result of results) if (result.status === "rejected") throw result.reason;
        await this.request(job,"join",work,2);
        if (createHash("sha256").update(await fs.readFile(object)).digest("hex") !== expected)
          throw Error("split object differs from the original");
        this.log("Verified parallel lift of IL2CPP group " + index);
      } else {
        await this.request(job,"shard",work);
      }
      return {object, targets:await fs.readFile(path.join(work,"targets.txt"),"utf8")};
    } catch (error) {
      if (this.closed) throw error;
      this.log("Retrying " + name + " group " + index + " with the original compiler: " + error.message);
      return original();
    }
  }
}
