import assert from "node:assert/strict";
import { createRequire } from "node:module";

const require = createRequire(import.meta.url);
const { createWebHostController, installWebHost } = require("../coreengine_web_host_loader.js");

function makeFakeModule(options = {}) {
  const state = {
    initialized: false,
    initDir: null,
    resetCount: 0,
    dispatches: [],
  };

  return {
    state,
    ccall(name, _returnType, _argTypes, args) {
      if (name === "coreengine_web_host_init") {
        state.initDir = args[0];
        if (options.initThrows) {
          throw new Error(options.initThrows);
        }
        if (options.initFailError) {
          state.initialized = false;
          return 0;
        }
        state.initialized = true;
        return 1;
      }
      if (name === "coreengine_web_host_last_error") {
        return options.initFailError || "";
      }
      if (name === "coreengine_web_host_dispatch") {
        state.dispatches.push(args[0]);
        if (options.dispatchThrows) {
          throw new Error(options.dispatchThrows);
        }
        return JSON.stringify({ ok: true, echo: args[0] });
      }
      if (name === "coreengine_web_host_reset") {
        state.resetCount += 1;
        state.initialized = false;
        return undefined;
      }
      throw new Error(`Unexpected ccall: ${name}`);
    },
  };
}

async function runTests() {
  // 1. Auto-init with custom COREENGINE_WEB_HOST_CONFIG + quotes/newlines/Unicode passthrough
  {
    const fakeMod = makeFakeModule();
    const fakeWindow = {
      COREENGINE_WEB_HOST_CONFIG: {
        moduleFactoryName: "CustomGameHost",
        dataDir: "/game_data",
        globalName: "CustomBridgeGlobal",
      },
      CustomGameHost: () => Promise.resolve(fakeMod),
    };

    const host = installWebHost(fakeWindow);
    assert.equal(fakeWindow.CustomBridgeGlobal, host, "Host must attach synchronously on configured globalName");
    assert.equal(host.isReady(), false, "Host should not be ready before async factory resolves");

    const ok = await host.readyPromise;
    assert.equal(ok, true);
    assert.equal(host.isReady(), true);
    assert.equal(host.getError(), "");
    assert.equal(fakeMod.state.initDir, "/game_data");

    const trickyPayload = JSON.stringify({
      cmd: "cast",
      text: 'Quote "here" \\ slash\nLine 2 — 🌿 café 日本語',
    });
    const rawResp = host.dispatch(trickyPayload);
    const parsed = JSON.parse(rawResp);
    assert.equal(parsed.ok, true);
    assert.equal(parsed.echo, trickyPayload);
    assert.equal(fakeMod.state.dispatches.length, 1);

    // Reset clears ready state and calls native reset
    host.reset();
    assert.equal(host.isReady(), false);
    assert.equal(fakeMod.state.resetCount, 1);
    const afterReset = JSON.parse(host.dispatch('{"cmd":"ping"}'));
    assert.equal(afterReset.ok, false);
    assert.ok(afterReset.error.length > 0);

    // Re-init after reset works
    const reOk = await host.init(fakeWindow.CustomGameHost, "/reinit_data");
    assert.equal(reOk, true);
    assert.equal(host.isReady(), true);
    assert.equal(fakeMod.state.initDir, "/reinit_data");
  }

  // 2. Init failure (rc === 0) propagates coreengine_web_host_last_error
  {
    const fakeMod = makeFakeModule({ initFailError: "Missing /data/spells.json" });
    const fakeWindow = {
      CoreEngineHostModule: () => Promise.resolve(fakeMod),
    };
    const host = installWebHost(fakeWindow);
    const ok = await host.readyPromise;
    assert.equal(ok, false);
    assert.equal(host.isReady(), false);
    assert.equal(host.getError(), "Missing /data/spells.json");

    const resp = JSON.parse(host.dispatch('{"cmd":"ping"}'));
    assert.equal(resp.ok, false);
    assert.equal(resp.error, "Missing /data/spells.json");
  }

  // 3. Factory rejection handled cleanly without unhandled promise rejection
  {
    let unhandled = false;
    const onUnhandled = () => {
      unhandled = true;
    };
    process.on("unhandledRejection", onUnhandled);

    const fakeWindow = {
      CoreEngineHostModule: () => Promise.reject(new Error("WASM fetch 404")),
    };
    const host = installWebHost(fakeWindow);
    const ok = await host.readyPromise;
    await new Promise((r) => setTimeout(r, 10));
    process.off("unhandledRejection", onUnhandled);

    assert.equal(unhandled, false, "Factory rejection must not cause unhandledRejection");
    assert.equal(ok, false);
    assert.equal(host.isReady(), false);
    assert.match(host.getError(), /WASM fetch 404/);
  }

  // 4. Deferred init when factory is missing at script load time
  {
    const fakeWindow = {};
    const host = installWebHost(fakeWindow);
    assert.equal(fakeWindow.CoreEngineWebHost, host);
    const initialOk = await host.readyPromise;
    assert.equal(initialOk, false);
    assert.equal(host.isReady(), false);
    assert.match(host.getError(), /Module factory 'CoreEngineHostModule' not found/);

    const fakeMod = makeFakeModule();
    const lateOk = await host.init(() => Promise.resolve(fakeMod), "/late_data");
    assert.equal(lateOk, true);
    assert.equal(host.isReady(), true);
    assert.equal(host.getError(), "");
    assert.equal(fakeMod.state.initDir, "/late_data");
  }

  // 5. ccall exception during dispatch wraps into valid {"ok":false,"error":"..."}
  {
    const fakeMod = makeFakeModule({ dispatchThrows: 'WASM trap "OOM"\nstack' });
    const host = createWebHostController({ dataDir: "/data" });
    const ok = await host.init(() => Promise.resolve(fakeMod));
    assert.equal(ok, true);

    const raw = host.dispatch('{"cmd":"crash"}');
    const parsed = JSON.parse(raw);
    assert.equal(parsed.ok, false);
    assert.equal(parsed.error, 'WASM trap "OOM"\nstack');
    assert.equal(host.getError(), 'WASM trap "OOM"\nstack');
  }

  // 6. Invalid module (missing ccall) fails cleanly
  {
    const host = createWebHostController();
    const ok = await host.init(() => Promise.resolve({}));
    assert.equal(ok, false);
    assert.equal(host.isReady(), false);
    assert.match(host.getError(), /ccall/);
  }

  console.log("OK: CoreEngine platform/web/coreengine_web_host_loader.js tests passed");
}

runTests().catch((err) => {
  console.error("FAIL:", err);
  process.exit(1);
});
