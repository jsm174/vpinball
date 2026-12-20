// Prototype, used when third-party libraries are side modules (VPX_WASM_SIDE_MODULES).
// SDL's inline JavaScript calls some of SDL's C functions by their JavaScript name (_Emscripten_HandlePointerGeneric,
// _SDL_free...). Emscripten only defines those names for functions of the main module, so they are published here
// once the side modules are loaded.
{
   const sideModuleJsNames = /^(Emscripten_|SDL_(malloc|calloc|realloc|free)$|SDLEmscripten|CallSDLEmscriptenMainFunction$|requestFullscreenThroughSDL$)/;
   const previous = Module['onRuntimeInitialized'];
   Module['onRuntimeInitialized'] = () => {
      for (const [name, value] of Object.entries(wasmImports))
         if (typeof value === 'function' && !value.stub && sideModuleJsNames.test(name) && !(('_' + name) in globalThis))
            globalThis['_' + name] = value;
      previous?.();
   };
}

// Plugins are side modules opened when VPX runs (VPX_WASM_SHARED_PLUGINS). Every thread loads each of them as it
// starts, and Emscripten makes that load asynchronous under JSPI, which a thread cannot do at that point ("trying to
// suspend without WebAssembly.promising"). A thread can compile and load a module synchronously, so it does.
if (ENVIRONMENT_IS_PTHREAD) {
   __dlopen_js = (handle) => BigInt(dlopenInternal(Number(handle), { loadAsync: false }));
}
