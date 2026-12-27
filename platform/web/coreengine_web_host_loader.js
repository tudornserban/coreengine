(function (root) {
  "use strict";

  var DEFAULT_CONFIG = {
    moduleFactoryName: "CoreEngineHostModule",
    dataDir: "/data",
    globalName: "CoreEngineWebHost",
  };

  function toErrorString(err, fallback) {
    if (err && typeof err === "object" && typeof err.message === "string" && err.message.length > 0) {
      return err.message;
    }
    if (err !== undefined && err !== null && String(err).length > 0) {
      return String(err);
    }
    return fallback || "Unknown web host error";
  }

  function makeErrorJson(message) {
    return JSON.stringify({
      ok: false,
      error: message || "CoreEngine web host error",
    });
  }

  function mergeConfig(base, override) {
    var result = {
      moduleFactoryName: DEFAULT_CONFIG.moduleFactoryName,
      dataDir: DEFAULT_CONFIG.dataDir,
      globalName: DEFAULT_CONFIG.globalName,
    };
    var sources = [base, override];
    for (var i = 0; i < sources.length; i += 1) {
      var src = sources[i];
      if (!src || typeof src !== "object") {
        continue;
      }
      if (typeof src.moduleFactoryName === "string" && src.moduleFactoryName.length > 0) {
        result.moduleFactoryName = src.moduleFactoryName;
      }
      if (typeof src.dataDir === "string") {
        result.dataDir = src.dataDir;
      }
      if (typeof src.globalName === "string" && src.globalName.length > 0) {
        result.globalName = src.globalName;
      }
    }
    return result;
  }

  function createWebHostController(config) {
    var cfg = mergeConfig(config, null);
    var activeModule = null;
    var ready = false;
    var currentError = "";
    var initGeneration = 0;

    function setFailure(message) {
      ready = false;
      currentError = message || "CoreEngine web host initialization failed";
    }

    var host = {
      readyPromise: Promise.resolve(false),

      isReady: function () {
        return ready && activeModule !== null;
      },

      getError: function () {
        return currentError;
      },

      dispatch: function (requestJsonString) {
        if (!ready || activeModule === null) {
          return makeErrorJson(currentError || "CoreEngine web host is not ready");
        }
        try {
          var payload = requestJsonString === null || requestJsonString === undefined
            ? ""
            : String(requestJsonString);
          var response = activeModule.ccall(
            "coreengine_web_host_dispatch",
            "string",
            ["string"],
            [payload]
          );
          if (response === null || response === undefined) {
            currentError = "CoreEngine web host returned null response";
            return makeErrorJson(currentError);
          }
          return String(response);
        } catch (err) {
          currentError = toErrorString(err, "Web host dispatch threw an exception");
          return makeErrorJson(currentError);
        }
      },

      reset: function () {
        initGeneration += 1;
        ready = false;
        currentError = "";
        if (activeModule !== null && typeof activeModule.ccall === "function") {
          try {
            activeModule.ccall("coreengine_web_host_reset", null, [], []);
          } catch (_err) {
            // Swallow errors on teardown to guarantee reset() never throws.
          }
        }
      },

      init: function (moduleFactory, dataDirOverride) {
        initGeneration += 1;
        var myGen = initGeneration;
        var effectiveDataDir = typeof dataDirOverride === "string" ? dataDirOverride : cfg.dataDir;

        ready = false;
        currentError = "";

        if (typeof moduleFactory !== "function") {
          setFailure("Invalid CoreEngine WASM module factory (expected function)");
          host.readyPromise = Promise.resolve(false);
          return host.readyPromise;
        }

        var promise = Promise.resolve()
          .then(function () {
            return moduleFactory();
          })
          .then(function (mod) {
            if (myGen !== initGeneration) {
              return false;
            }
            if (!mod || typeof mod.ccall !== "function") {
              activeModule = null;
              setFailure("Resolved Emscripten module does not expose ccall()");
              return false;
            }
            activeModule = mod;
            var rc = mod.ccall(
              "coreengine_web_host_init",
              "number",
              ["string"],
              [effectiveDataDir]
            );
            if (rc !== 1) {
              var nativeErr = "";
              try {
                nativeErr = mod.ccall("coreengine_web_host_last_error", "string", [], []) || "";
              } catch (_err) {
                nativeErr = "";
              }
              setFailure(nativeErr || ("coreengine_web_host_init failed with code " + String(rc)));
              return false;
            }
            ready = true;
            currentError = "";
            return true;
          })
          .catch(function (err) {
            if (myGen !== initGeneration) {
              return false;
            }
            activeModule = null;
            setFailure(toErrorString(err, "Failed to initialize CoreEngine WASM module"));
            return false;
          });

        host.readyPromise = promise;
        return promise;
      },
    };

    host._setUnavailableError = function (message) {
      initGeneration += 1;
      activeModule = null;
      setFailure(message);
      host.readyPromise = Promise.resolve(false);
    };

    return host;
  }

  function installWebHost(globalScope, configOverride) {
    var target = globalScope || root || {};
    var cfg = mergeConfig(target.COREENGINE_WEB_HOST_CONFIG, configOverride);
    var host = createWebHostController(cfg);

    // Attach synchronously at script load time so Godot can query it immediately.
    target[cfg.globalName] = host;

    var factory = target[cfg.moduleFactoryName];
    if (typeof factory === "function") {
      host.init(factory, cfg.dataDir);
    } else {
      host._setUnavailableError("Module factory '" + cfg.moduleFactoryName + "' not found");
    }

    return host;
  }

  if (typeof module !== "undefined" && module.exports) {
    module.exports = {
      createWebHostController: createWebHostController,
      installWebHost: installWebHost,
    };
  }

  if (typeof window !== "undefined") {
    installWebHost(window);
  }
})(typeof globalThis !== "undefined" ? globalThis : this);
