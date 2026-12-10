// The offline builder's page. It runs the web builder's own workers
// (windows-worker.js, linux-worker.js) and hands the result to the builder
// program, which saves it.
const $ = id => document.getElementById(id);
const say = text => fetch("log", {method: "POST", body: text}).catch(() => {});
function log(text) {
  $("log").textContent += text + "\n";
  say(text);
}
const platform = () => document.querySelector("input[name=platform]:checked")?.value;
let info, building = false;

function update() {
  $("build").disabled = building || !platform() || !$("game").files[0] || !$("master").files[0];
}

async function build(target, game, master) {
  building = true;
  update();
  $("log").textContent = "";
  try {
    const blob = await new Promise((resolve, reject) => {
      const worker = new Worker(target + "-worker.js", {type: "module"});
      const end = (act, value) => { worker.terminate(); act(value); };
      worker.onerror = event => end(reject, Error(event.message || "The build worker could not start."));
      worker.onmessage = ({data}) => {
        if (data.type === "log") log(data.value);
        if (data.type === "error") end(reject, Error(data.value));
        if (data.type === "done") end(resolve, data.value.blob);
      };
      worker.postMessage({platform: target, game, master, windowsRuntime: info.windowsRuntime, linuxRelease: info.linuxRelease});
    });
    log("Saving the build…");
    const saved = await fetch("result/" + target, {method: "POST", body: blob});
    if (!saved.ok) throw Error(await saved.text());
    const {path} = await saved.json();
    $("log").textContent += "Done. Saved as " + path + "\n" + (target === "linux"
      ? "Extract the tar on Linux and run ./Play.sh. The runtime is inside it, so the first start downloads nothing.\n"
      : "Put the EXE in a folder of its own and open it.\n");
  } catch (error) {
    $("log").textContent += "Build failed: " + (error.message || error) + "\n";
    await fetch("failed", {method: "POST", body: "Build failed: " + (error.stack || error)}).catch(() => {});
  } finally {
    building = false;
    update();
  }
}

async function input(name) {
  const response = await fetch("input/" + name);
  if (!response.ok) throw Error("Unable to read the " + name);
  return response.blob();
}

try {
  info = await (await fetch("info")).json();
  $("release").textContent = `reincomp ${info.version} on Bunker ${info.bunkerVersion}. Builds are saved in ${info.out}`;
  for (const radio of document.querySelectorAll("input[name=platform]")) {
    radio.disabled = !info[radio.value];
    radio.addEventListener("change", update);
  }
  const first = document.querySelector("input[name=platform]:not(:disabled)" +
    (navigator.platform.startsWith("Win") ? "" : "[value=linux]")) || document.querySelector("input[name=platform]:not(:disabled)");
  if (first) first.checked = true;
  $("game").addEventListener("change", update);
  $("master").addEventListener("change", update);
  $("build").addEventListener("click", () => build(platform(), $("game").files[0], $("master").files[0]));
  update();
  if (info.auto) await build(info.auto, await input("apk"), await input("master"));
} catch (error) {
  $("log").textContent = "The builder program is not answering. Start it again.\n" + error;
  fetch("failed", {method: "POST", body: String(error.stack || error)}).catch(() => {});
}
