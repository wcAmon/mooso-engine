/* mooso.js：mooso-engine 的瀏覽器外殼。
 *
 * 引擎本體是一個 WebAssembly 模組（mooso.wasm），它不碰瀏覽器；這個檔案負責其餘的事：
 *   畫面    把引擎呼叫的 OpenGL ES 3 函式轉給 WebGL2
 *   輸入    鍵盤滑鼠（抓住滑鼠轉鏡頭）、觸控（虛擬搖桿與按鈕）、手把，全部轉成同一組數字
 *   介面    血條、擊破數、彈藥、準星、載入／開始／結算畫面（DOM）
 *   音效    Web Audio 當場合成，不需要音檔
 *   世界    引擎要一塊地形時去抓（後端服務或預先烘好的區域檔），抓到再交回引擎
 *   連線    把輸入送給伺服器、把伺服器的快照交給引擎（WebSocket；Nomen Land 走 nomen/match）
 *   畫質    量每格花多久，太慢就先降解析度、再降畫質級數
 *
 * 用法：
 *   <div id="game"></div>
 *   <script src="mooso.js"></script>
 *   <script>Mooso.start({ mount: document.getElementById('game'), pack: 'game.json', wasm: 'mooso.wasm' })</script>
 *
 * 沒有 import／export，也不需要打包工具；放進沙盒 iframe（沒有 origin、沒有 localStorage）也能跑。
 */
(function (global) {
  'use strict';

  var VERSION = '0.1.0';
  var BTN = { light: 1, heavy: 2, jump: 4, guard: 8, dodge: 16, sprint: 32, fire: 64, aim: 128, reload: 256, special: 512, use: 1024 };
  var HUD = { hp: 0, kills: 1, combo: 2, wave: 3, alive: 4, ammo: 5, mag: 6, goal: 7, state: 8, time: 9, timeLimit: 10, loading: 11, hitMarker: 12, damageFlash: 13, reloading: 14, shooter: 15, objective: 16, aim: 17 };
  var STAT = { simMs: 0, animMs: 1, worldMs: 2, ents: 3, drawn: 4, draws: 5, tris: 6, lights: 7, giPending: 8, nodes: 9, pending: 10, camX: 11, camY: 12, camZ: 13, camYaw: 14, camPitch: 15, flyDist: 16, flyHoles: 17, flyMaxPending: 18 };

  // ------------------------------------------------------------------ 小工具
  function clamp(v, a, b) { return v < a ? a : v > b ? b : v; }
  function el(tag, css, text) {
    var e = document.createElement(tag);
    if (css) e.style.cssText = css;
    if (text != null) e.textContent = text;
    return e;
  }
  function nextFrame() { return new Promise(function (r) { requestAnimationFrame(function () { r(); }); }); }
  function b64ToBytes(s) {
    var bin = atob(s), n = bin.length, out = new Uint8Array(n);
    for (var i = 0; i < n; i++) out[i] = bin.charCodeAt(i);
    return out;
  }
  function Table() { this.a = [null]; this.free = []; }
  Table.prototype.add = function (o) { var i = this.free.length ? this.free.pop() : this.a.length; this.a[i] = o; return i; };
  Table.prototype.del = function (i) { if (i > 0 && this.a[i]) { this.a[i] = null; this.free.push(i); } };

  // ------------------------------------------------------------------ OpenGL ES 3 → WebGL2
  // 引擎用整數代表 GL 物件；這裡用表格對回 WebGL 的物件。記憶體變大時 ArrayBuffer 會換新的，所以每次用之前先看一眼。
  function makeGL(gl, memRef) {
    var T = { prog: new Table(), shader: new Table(), buf: new Table(), vao: new Table(), tex: new Table(), fbo: new Table(), rbo: new Table(), loc: new Table() };
    var dec = new TextDecoder(), enc = new TextEncoder();
    var buf = null, U8, U16, U32, I32, F32;
    function V() {
      var b = memRef.memory.buffer;
      if (b !== buf) { buf = b; U8 = new Uint8Array(b); U16 = new Uint16Array(b); U32 = new Uint32Array(b); I32 = new Int32Array(b); F32 = new Float32Array(b); }
    }
    function str(p) { V(); var e = p; while (U8[e]) e++; return dec.decode(U8.subarray(p, e)); }
    function putStr(s, max, lenPtr, out) {
      V();
      var b = enc.encode(s), n = Math.max(0, Math.min(b.length, max - 1));
      if (out && max > 0) { U8.set(b.subarray(0, n), out); U8[out + n] = 0; }
      if (lenPtr) I32[lenPtr >> 2] = n;
    }
    function gen(table, make) { return function (n, p) { V(); for (var i = 0; i < n; i++) U32[(p >> 2) + i] = table.add(make()); }; }
    function del(table, kill) { return function (n, p) { V(); for (var i = 0; i < n; i++) { var id = U32[(p >> 2) + i]; if (id && table.a[id]) { kill(table.a[id]); table.del(id); } } }; }
    function texData(target3d, args) {
      // 依 type 選對的檢視；偏移量以「元素」計
      V();
      var type = args.type, p = args.ptr, view, off;
      if (type === 0x1401) { view = U8; off = p; }                                           // UNSIGNED_BYTE
      else if (type === 0x1406) { view = F32; off = p >> 2; }                                // FLOAT
      else if (type === 0x140B || type === 0x1403) { view = U16; off = p >> 1; }             // HALF_FLOAT、UNSIGNED_SHORT
      else if (type === 0x1405 || type === 0x84FA || type === 0x8368) { view = U32; off = p >> 2; }
      else if (type === 0x1404) { view = I32; off = p >> 2; }
      else { view = U8; off = p; }
      return [view, off];
    }
    var G = {
      glActiveTexture: function (u) { gl.activeTexture(u); },
      glAttachShader: function (p, s) { gl.attachShader(T.prog.a[p], T.shader.a[s]); },
      glBindAttribLocation: function (p, i, n) { gl.bindAttribLocation(T.prog.a[p], i, str(n)); },
      glBindBuffer: function (t, b) { gl.bindBuffer(t, T.buf.a[b]); },
      glBindBufferBase: function (t, i, b) { gl.bindBufferBase(t, i, T.buf.a[b]); },
      glBindFramebuffer: function (t, f) { gl.bindFramebuffer(t, T.fbo.a[f]); },
      glBindRenderbuffer: function (t, r) { gl.bindRenderbuffer(t, T.rbo.a[r]); },
      glBindTexture: function (t, x) { gl.bindTexture(t, T.tex.a[x]); },
      glBindVertexArray: function (v) { gl.bindVertexArray(T.vao.a[v]); },
      glBlendColor: function (r, g, b, a) { gl.blendColor(r, g, b, a); },
      glBlendEquation: function (m) { gl.blendEquation(m); },
      glBlendFunc: function (s, d) { gl.blendFunc(s, d); },
      glBlendFuncSeparate: function (a, b, c, d) { gl.blendFuncSeparate(a, b, c, d); },
      glBlitFramebuffer: function (a, b, c, d, e, f, g, h, m, fl) { gl.blitFramebuffer(a, b, c, d, e, f, g, h, m, fl); },
      glBufferData: function (t, size, p, usage) { V(); if (p) gl.bufferData(t, U8, usage, p, size); else gl.bufferData(t, size, usage); },
      glBufferSubData: function (t, off, size, p) { V(); if (size > 0) gl.bufferSubData(t, off, U8, p, size); },
      glCheckFramebufferStatus: function (t) { return gl.checkFramebufferStatus(t); },
      glClear: function (m) { gl.clear(m); },
      glClearBufferfv: function (b, i, p) { V(); gl.clearBufferfv(b, i, F32, p >> 2); },
      glClearColor: function (r, g, b, a) { gl.clearColor(r, g, b, a); },
      glClearDepthf: function (d) { gl.clearDepth(d); },
      glColorMask: function (r, g, b, a) { gl.colorMask(!!r, !!g, !!b, !!a); },
      glCompileShader: function (s) { gl.compileShader(T.shader.a[s]); },
      glCreateProgram: function () { return T.prog.add(gl.createProgram()); },
      glCreateShader: function (t) { return T.shader.add(gl.createShader(t)); },
      glCullFace: function (m) { gl.cullFace(m); },
      glDeleteBuffers: del(T.buf, function (o) { gl.deleteBuffer(o); }),
      glDeleteFramebuffers: del(T.fbo, function (o) { gl.deleteFramebuffer(o); }),
      glDeleteProgram: function (p) { if (T.prog.a[p]) { gl.deleteProgram(T.prog.a[p]); T.prog.del(p); } },
      glDeleteRenderbuffers: del(T.rbo, function (o) { gl.deleteRenderbuffer(o); }),
      glDeleteShader: function (s) { if (T.shader.a[s]) { gl.deleteShader(T.shader.a[s]); T.shader.del(s); } },
      glDeleteTextures: del(T.tex, function (o) { gl.deleteTexture(o); }),
      glDeleteVertexArrays: del(T.vao, function (o) { gl.deleteVertexArray(o); }),
      glDepthFunc: function (f) { gl.depthFunc(f); },
      glDepthMask: function (f) { gl.depthMask(!!f); },
      glDisable: function (c) { gl.disable(c); },
      glDrawArrays: function (m, f, c) { gl.drawArrays(m, f, c); },
      glDrawArraysInstanced: function (m, f, c, n) { gl.drawArraysInstanced(m, f, c, n); },
      glDrawBuffers: function (n, p) { V(); var a = []; for (var i = 0; i < n; i++) a.push(U32[(p >> 2) + i]); gl.drawBuffers(a); },
      glDrawElements: function (m, c, t, o) { gl.drawElements(m, c, t, o); },
      glDrawElementsInstanced: function (m, c, t, o, n) { gl.drawElementsInstanced(m, c, t, o, n); },
      glEnable: function (c) { gl.enable(c); },
      glEnableVertexAttribArray: function (i) { gl.enableVertexAttribArray(i); },
      glFinish: function () {},
      glFlush: function () { gl.flush(); },
      glFramebufferRenderbuffer: function (t, a, rt, r) { gl.framebufferRenderbuffer(t, a, rt, T.rbo.a[r]); },
      glFramebufferTexture2D: function (t, a, tt, x, l) { gl.framebufferTexture2D(t, a, tt, T.tex.a[x], l); },
      glFramebufferTextureLayer: function (t, a, x, l, layer) { gl.framebufferTextureLayer(t, a, T.tex.a[x], l, layer); },
      glFrontFace: function (m) { gl.frontFace(m); },
      glGenBuffers: gen(T.buf, function () { return gl.createBuffer(); }),
      glGenFramebuffers: gen(T.fbo, function () { return gl.createFramebuffer(); }),
      glGenRenderbuffers: gen(T.rbo, function () { return gl.createRenderbuffer(); }),
      glGenTextures: gen(T.tex, function () { return gl.createTexture(); }),
      glGenVertexArrays: gen(T.vao, function () { return gl.createVertexArray(); }),
      glGenerateMipmap: function (t) { gl.generateMipmap(t); },
      glGetError: function () { return gl.getError(); },
      glGetIntegerv: function (n, p) { V(); var v = gl.getParameter(n); I32[p >> 2] = typeof v === 'number' ? v : 0; },
      glGetProgramInfoLog: function (p, max, lenPtr, out) { putStr(gl.getProgramInfoLog(T.prog.a[p]) || '', max, lenPtr, out); },
      glGetProgramiv: function (p, n, out) {
        V();
        if (n === 0x8B84) I32[out >> 2] = (gl.getProgramInfoLog(T.prog.a[p]) || '').length * 3 + 1;
        else { var v = gl.getProgramParameter(T.prog.a[p], n); I32[out >> 2] = typeof v === 'boolean' ? (v ? 1 : 0) : v; }
      },
      glGetShaderInfoLog: function (s, max, lenPtr, out) { putStr(gl.getShaderInfoLog(T.shader.a[s]) || '', max, lenPtr, out); },
      glGetShaderiv: function (s, n, out) {
        V();
        if (n === 0x8B84) I32[out >> 2] = (gl.getShaderInfoLog(T.shader.a[s]) || '').length * 3 + 1;
        else { var v = gl.getShaderParameter(T.shader.a[s], n); I32[out >> 2] = typeof v === 'boolean' ? (v ? 1 : 0) : v; }
      },
      glGetUniformBlockIndex: function (p, n) { return gl.getUniformBlockIndex(T.prog.a[p], str(n)); },
      glGetUniformLocation: function (p, n) { var l = gl.getUniformLocation(T.prog.a[p], str(n)); return l ? T.loc.add(l) : -1; },
      glInvalidateFramebuffer: function (t, n, p) { V(); var a = []; for (var i = 0; i < n; i++) a.push(U32[(p >> 2) + i]); gl.invalidateFramebuffer(t, a); },
      glLinkProgram: function (p) { gl.linkProgram(T.prog.a[p]); },
      glPixelStorei: function (n, v) { gl.pixelStorei(n, v); },
      glPolygonOffset: function (f, u) { gl.polygonOffset(f, u); },
      glReadBuffer: function (m) { gl.readBuffer(m); },
      glReadPixels: function (x, y, w, h, f, t, p) { var d = texData(false, { type: t, ptr: p }); gl.readPixels(x, y, w, h, f, t, d[0], d[1]); },
      glRenderbufferStorage: function (t, f, w, h) { gl.renderbufferStorage(t, f, w, h); },
      glRenderbufferStorageMultisample: function (t, s, f, w, h) { gl.renderbufferStorageMultisample(t, s, f, w, h); },
      glScissor: function (x, y, w, h) { gl.scissor(x, y, w, h); },
      glShaderSource: function (s, n, pp, pl) {
        V();
        var src = '';
        for (var i = 0; i < n; i++) {
          var p = U32[(pp >> 2) + i], len = pl ? I32[(pl >> 2) + i] : -1;
          src += len >= 0 ? dec.decode(U8.subarray(p, p + len)) : str(p);
        }
        gl.shaderSource(T.shader.a[s], src);
      },
      glTexImage2D: function (t, l, inf, w, h, b, f, ty, p) { if (p) { var d = texData(false, { type: ty, ptr: p }); gl.texImage2D(t, l, inf, w, h, b, f, ty, d[0], d[1]); } else gl.texImage2D(t, l, inf, w, h, b, f, ty, null); },
      glTexImage3D: function (t, l, inf, w, h, dp, b, f, ty, p) { if (p) { var d = texData(true, { type: ty, ptr: p }); gl.texImage3D(t, l, inf, w, h, dp, b, f, ty, d[0], d[1]); } else gl.texImage3D(t, l, inf, w, h, dp, b, f, ty, null); },
      glTexParameterf: function (t, n, v) { gl.texParameterf(t, n, v); },
      glTexParameteri: function (t, n, v) { gl.texParameteri(t, n, v); },
      glTexStorage2D: function (t, l, f, w, h) { gl.texStorage2D(t, l, f, w, h); },
      glTexStorage3D: function (t, l, f, w, h, d) { gl.texStorage3D(t, l, f, w, h, d); },
      glTexSubImage2D: function (t, l, x, y, w, h, f, ty, p) { var d = texData(false, { type: ty, ptr: p }); gl.texSubImage2D(t, l, x, y, w, h, f, ty, d[0], d[1]); },
      glTexSubImage3D: function (t, l, x, y, z, w, h, dp, f, ty, p) { var d = texData(true, { type: ty, ptr: p }); gl.texSubImage3D(t, l, x, y, z, w, h, dp, f, ty, d[0], d[1]); },
      glUniform1f: function (l, a) { if (l >= 0) gl.uniform1f(T.loc.a[l], a); },
      glUniform1i: function (l, a) { if (l >= 0) gl.uniform1i(T.loc.a[l], a); },
      glUniform2f: function (l, a, b) { if (l >= 0) gl.uniform2f(T.loc.a[l], a, b); },
      glUniform3f: function (l, a, b, c) { if (l >= 0) gl.uniform3f(T.loc.a[l], a, b, c); },
      glUniform4f: function (l, a, b, c, d) { if (l >= 0) gl.uniform4f(T.loc.a[l], a, b, c, d); },
      glUniform1fv: function (l, n, p) { V(); if (l >= 0) gl.uniform1fv(T.loc.a[l], F32, p >> 2, n); },
      glUniform3fv: function (l, n, p) { V(); if (l >= 0) gl.uniform3fv(T.loc.a[l], F32, p >> 2, n * 3); },
      glUniform4fv: function (l, n, p) { V(); if (l >= 0) gl.uniform4fv(T.loc.a[l], F32, p >> 2, n * 4); },
      glUniformMatrix4fv: function (l, n, tr, p) { V(); if (l >= 0) gl.uniformMatrix4fv(T.loc.a[l], !!tr, F32, p >> 2, n * 16); },
      glUniformBlockBinding: function (p, i, b) { gl.uniformBlockBinding(T.prog.a[p], i, b); },
      glUseProgram: function (p) { gl.useProgram(T.prog.a[p]); },
      glVertexAttribDivisor: function (i, d) { gl.vertexAttribDivisor(i, d); },
      glVertexAttribIPointer: function (i, s, t, st, o) { gl.vertexAttribIPointer(i, s, t, st, o); },
      glVertexAttribPointer: function (i, s, t, nrm, st, o) { gl.vertexAttribPointer(i, s, t, !!nrm, st, o); },
      glViewport: function (x, y, w, h) { gl.viewport(x, y, w, h); }
    };
    return G;
  }

  // ------------------------------------------------------------------ WASI：引擎只用得到時鐘與 printf
  function makeWasi(memRef, log) {
    var dec = new TextDecoder(), line = ['', '', ''];
    return {
      fd_write: function (fd, iov, n, pw) {
        var dv = new DataView(memRef.memory.buffer), u8 = new Uint8Array(memRef.memory.buffer), total = 0, k = fd === 2 ? 2 : 1;
        for (var i = 0; i < n; i++) {
          var p = dv.getUint32(iov + i * 8, true), l = dv.getUint32(iov + i * 8 + 4, true);
          line[k] += dec.decode(u8.subarray(p, p + l)); total += l;
        }
        var cut;
        while ((cut = line[k].indexOf('\n')) >= 0) { log(k === 2 ? 'error' : 'log', line[k].slice(0, cut)); line[k] = line[k].slice(cut + 1); }
        dv.setUint32(pw, total, true);
        return 0;
      },
      fd_close: function () { return 0; },
      fd_seek: function () { return 70; },
      fd_read: function () { return 8; },
      fd_fdstat_get: function () { return 8; },
      fd_prestat_get: function () { return 8; },
      fd_prestat_dir_name: function () { return 8; },
      path_open: function () { return 44; },
      environ_sizes_get: function (pc, ps) { var dv = new DataView(memRef.memory.buffer); dv.setUint32(pc, 0, true); dv.setUint32(ps, 0, true); return 0; },
      environ_get: function () { return 0; },
      args_sizes_get: function (pc, ps) { var dv = new DataView(memRef.memory.buffer); dv.setUint32(pc, 0, true); dv.setUint32(ps, 0, true); return 0; },
      args_get: function () { return 0; },
      random_get: function (p, n) { var u8 = new Uint8Array(memRef.memory.buffer, p, n); for (var i = 0; i < n; i++) u8[i] = (Math.random() * 256) | 0; return 0; },
      clock_time_get: function (id, prec, out) {
        var ns = BigInt(Math.round(performance.now() * 1000)) * 1000n;
        new DataView(memRef.memory.buffer).setBigUint64(out, ns, true);
        return 0;
      },
      poll_oneoff: function () { return 52; },
      sched_yield: function () { return 0; },
      proc_exit: function (code) { throw new Error('mooso：引擎結束（' + code + '）'); }
    };
  }

  // ------------------------------------------------------------------ 音效：當場合成
  function makeAudio() {
    var AC = global.AudioContext || global.webkitAudioContext;
    if (!AC) return { play: function () {}, resume: function () {}, volume: function () {} };
    var ctx = null, master = null, noise = null, last = {}, voices = 0;
    function ensure() {
      if (ctx) return true;
      try { ctx = new AC(); } catch (e) { return false; }
      var comp = ctx.createDynamicsCompressor();
      master = ctx.createGain(); master.gain.value = 0.55;
      master.connect(comp); comp.connect(ctx.destination);
      var n = ctx.sampleRate | 0, b = ctx.createBuffer(1, n, ctx.sampleRate), d = b.getChannelData(0), s = 12345;
      for (var i = 0; i < n; i++) { s = (s * 1664525 + 1013904223) >>> 0; d[i] = s / 2147483648 - 1; }
      noise = b;
      return true;
    }
    function out(gain, pan) {
      var g = ctx.createGain(); g.gain.value = gain;
      if (ctx.createStereoPanner) { var p = ctx.createStereoPanner(); p.pan.value = clamp(pan, -1, 1); g.connect(p); p.connect(master); }
      else g.connect(master);
      return g;
    }
    function env(node, t, a, peak, d) { node.gain.setValueAtTime(0.0001, t); node.gain.exponentialRampToValueAtTime(Math.max(peak, 0.0002), t + a); node.gain.exponentialRampToValueAtTime(0.0001, t + a + d); }
    function tone(dst, t, type, f0, f1, dur, peak) {
      var o = ctx.createOscillator(), g = ctx.createGain();
      o.type = type; o.frequency.setValueAtTime(f0, t); o.frequency.exponentialRampToValueAtTime(Math.max(f1, 1), t + dur);
      env(g, t, 0.004, peak, dur); o.connect(g); g.connect(dst); o.start(t); o.stop(t + dur + 0.05);
      voices++; o.onended = function () { voices--; };
    }
    function hiss(dst, t, ftype, f0, f1, q, dur, peak) {
      var s = ctx.createBufferSource(), f = ctx.createBiquadFilter(), g = ctx.createGain();
      s.buffer = noise; s.loop = true; f.type = ftype; f.Q.value = q;
      f.frequency.setValueAtTime(f0, t); f.frequency.exponentialRampToValueAtTime(Math.max(f1, 10), t + dur);
      env(g, t, 0.003, peak, dur); s.connect(f); f.connect(g); g.connect(dst);
      s.start(t, Math.random() * 0.8); s.stop(t + dur + 0.05);
      voices++; s.onended = function () { voices--; };
    }
    // 每一種事件一個小配方；gain 已含距離衰減
    var R = {
      1: function (d, t, v) { hiss(d, t, 'lowpass', 2400, 500, 0.7, 0.09, 0.9); tone(d, t, 'sine', 170, 55, 0.11, 0.8); },                    // 命中
      2: function (d, t) { tone(d, t, 'square', 1250, 900, 0.07, 0.25); tone(d, t, 'triangle', 1900, 1500, 0.09, 0.3); hiss(d, t, 'highpass', 3000, 5000, 0.5, 0.05, 0.25); },   // 擋住
      3: function (d, t) { tone(d, t, 'sine', 120, 38, 0.22, 0.9); hiss(d, t, 'lowpass', 900, 200, 0.6, 0.18, 0.5); },                         // 擊倒
      4: function (d, t) { hiss(d, t, 'bandpass', 500, 2200, 1.4, 0.13, 0.22); },                                                              // 揮空
      5: function (d, t) { hiss(d, t, 'highpass', 900, 300, 0.4, 0.1, 0.9); tone(d, t, 'sine', 210, 48, 0.1, 0.8); hiss(d, t + 0.02, 'lowpass', 1400, 300, 0.5, 0.22, 0.3); },   // 開火
      6: function (d, t) { hiss(d, t, 'bandpass', 2600, 1200, 1.2, 0.04, 0.3); },                                                              // 子彈打到東西
      7: function (d, t) { hiss(d, t, 'lowpass', 420, 160, 0.6, 0.05, 0.14); },                                                                // 腳步
      9: function (d, t) { tone(d, t, 'sawtooth', 250, 150, 0.26, 0.22); hiss(d, t, 'bandpass', 900, 700, 2.5, 0.2, 0.12); },                  // 吆喝
      10: function (d, t) { tone(d, t, 'sine', 110, 45, 0.12, 0.5); hiss(d, t, 'lowpass', 600, 200, 0.6, 0.08, 0.3); },                        // 落地
      11: function (d, t) { hiss(d, t, 'bandpass', 400, 1100, 1.0, 0.12, 0.14); },                                                             // 起跳
      12: function (d, t) { tone(d, t, 'square', 1600, 900, 0.025, 0.2); tone(d, t + 0.16, 'square', 1100, 700, 0.03, 0.22); hiss(d, t + 0.3, 'bandpass', 1800, 900, 2, 0.06, 0.2); },   // 換彈
      13: function (d, t) { tone(d, t, 'triangle', 330, 660, 0.35, 0.35); },                                                                   // 新的一波
      14: function (d, t) { tone(d, t, 'triangle', 523, 523, 0.18, 0.4); tone(d, t + 0.16, 'triangle', 659, 659, 0.18, 0.4); tone(d, t + 0.32, 'triangle', 784, 784, 0.5, 0.45); },   // 勝利
      15: function (d, t) { tone(d, t, 'sawtooth', 330, 220, 0.3, 0.25); tone(d, t + 0.28, 'sawtooth', 220, 110, 0.6, 0.3); },                  // 失敗
      16: function (d, t) { hiss(d, t, 'highpass', 1500, 4000, 0.5, 0.22, 0.7); tone(d, t, 'square', 320, 90, 0.2, 0.4); },                    // 破防
      17: function (d, t) { tone(d, t, 'square', 2000, 1200, 0.02, 0.15); }                                                                    // 沒子彈
    };
    return {
      resume: function () { if (ensure() && ctx.state === 'suspended') ctx.resume(); },
      volume: function (v) { if (ensure()) master.gain.value = v; },
      // x,y,z：相對聽者（世界方向）；yaw：鏡頭朝向，用來算左右
      play: function (type, x, y, z, v, yaw) {
        if (!ctx || ctx.state !== 'running' || !R[type] || voices > 40) return;
        var now = ctx.currentTime, gap = type === 7 ? 0.09 : type === 1 || type === 6 ? 0.03 : 0.02;
        if (last[type] != null && now - last[type] < gap) return;
        var d = Math.sqrt(x * x + y * y + z * z);
        if (d > 60) return;
        last[type] = now;
        var gain = (type >= 13 && type <= 15 ? 1 : 1 / (1 + d * 0.16)) * (type === 7 ? 0.7 : 1);
        var pan = d > 0.5 ? (x * Math.cos(yaw) + z * Math.sin(yaw)) / d * 0.8 : 0;
        R[type](out(gain, pan), now, v);
      }
    };
  }

  // ------------------------------------------------------------------ 輸入：鍵鼠、觸控、手把 → 同一組數字
  var KEYS_ACTION = { KeyW: 'up', KeyS: 'down', KeyA: 'left', KeyD: 'right', ArrowUp: 'up', ArrowDown: 'down', ArrowLeft: 'left', ArrowRight: 'right',
    Space: 'jump', ShiftLeft: 'sprint', ShiftRight: 'sprint', KeyF: 'guard', KeyQ: 'dodge', KeyE: 'special', KeyJ: 'light', KeyK: 'heavy' };
  var KEYS_SHOOTER = { KeyW: 'up', KeyS: 'down', KeyA: 'left', KeyD: 'right', ArrowUp: 'up', ArrowDown: 'down', ArrowLeft: 'left', ArrowRight: 'right',
    Space: 'jump', ShiftLeft: 'sprint', ShiftRight: 'sprint', KeyR: 'reload', KeyQ: 'dodge', KeyE: 'use', KeyF: 'special' };
  function makeInput(root, canvas, cfg) {
    var S = { mx: 0, my: 0, lookX: 0, lookY: 0, held: 0, pressed: 0, touch: false, locked: false, wantLock: false };
    var keys = {}, dirs = { up: 0, down: 0, left: 0, right: 0 }, mouseHeld = 0, touchHeld = 0, padHeld = 0, padPrev = 0, aimToggle = false;
    var shooter = !!cfg.shooter, map = Object.assign({}, shooter ? KEYS_SHOOTER : KEYS_ACTION, cfg.keys || {});
    var sens = cfg.sensitivity || 1, active = false;
    function press(name) { if (BTN[name]) S.pressed |= BTN[name]; }
    function onKey(e, down) {
      var a = map[e.code];
      if (!a || !active) return;
      if (e.repeat) { e.preventDefault(); return; }
      if (a in dirs) dirs[a] = down ? 1 : 0;
      else if (down) { keys[a] = 1; press(a); } else delete keys[a];
      e.preventDefault();
    }
    function kd(e) { onKey(e, true); } function ku(e) { onKey(e, false); }
    global.addEventListener('keydown', kd); global.addEventListener('keyup', ku);
    global.addEventListener('blur', function () { keys = {}; dirs.up = dirs.down = dirs.left = dirs.right = 0; mouseHeld = 0; });
    // 滑鼠：抓住之後移動＝轉鏡頭
    canvas.addEventListener('mousedown', function (e) {
      if (!active || S.touch) return;
      if (!S.locked) { lock(); return; }
      var name = e.button === 0 ? (shooter ? 'fire' : 'light') : e.button === 2 ? (shooter ? 'aim' : 'heavy') : e.button === 1 ? 'guard' : null;
      if (name) { mouseHeld |= BTN[name]; press(name); }
      e.preventDefault();
    });
    global.addEventListener('mouseup', function (e) {
      var name = e.button === 0 ? (shooter ? 'fire' : 'light') : e.button === 2 ? (shooter ? 'aim' : 'heavy') : e.button === 1 ? 'guard' : null;
      if (name) mouseHeld &= ~BTN[name];
    });
    canvas.addEventListener('contextmenu', function (e) { e.preventDefault(); });
    document.addEventListener('mousemove', function (e) {
      if (!S.locked || !active) return;
      var k = 0.0022 * sens * (S.aiming ? 0.55 : 1);
      S.lookX += (e.movementX || 0) * k; S.lookY -= (e.movementY || 0) * k;
    });
    function lock() { S.wantLock = true; if (canvas.requestPointerLock) { try { var p = canvas.requestPointerLock(); if (p && p.catch) p.catch(function () {}); } catch (e) {} } }
    document.addEventListener('pointerlockchange', function () { S.locked = document.pointerLockElement === canvas; if (!S.locked) { mouseHeld = 0; if (cfg.onUnlock) cfg.onUnlock(); } else if (cfg.onLock) cfg.onLock(); });

    // 觸控：左半邊是搖桿（按下的地方就是中心），右半邊拖曳＝轉鏡頭，右下角是按鈕
    var ui = el('div', 'position:absolute;inset:0;display:none;touch-action:none;user-select:none;-webkit-user-select:none;z-index:3');
    var stickBase = el('div', 'position:absolute;width:112px;height:112px;margin:-56px 0 0 -56px;border-radius:50%;border:2px solid rgba(255,255,255,.35);background:rgba(255,255,255,.06);display:none;pointer-events:none');
    var stickKnob = el('div', 'position:absolute;width:52px;height:52px;margin:-26px 0 0 -26px;border-radius:50%;background:rgba(255,255,255,.45);display:none;pointer-events:none');
    ui.appendChild(stickBase); ui.appendChild(stickKnob);
    root.appendChild(ui);
    var buttons = [];
    function addButton(label, name, right, bottom, size, opt) {
      var b = el('div', 'position:absolute;right:' + right + 'px;bottom:' + bottom + 'px;width:' + size + 'px;height:' + size + 'px;border-radius:50%;' +
        'border:2px solid rgba(255,255,255,.55);background:rgba(20,24,30,.42);color:#fff;font:600 ' + Math.round(size * 0.3) + 'px system-ui,sans-serif;' +
        'display:flex;align-items:center;justify-content:center;touch-action:none', label);
      b.dataset.btn = name;
      ui.appendChild(b);
      buttons.push({ el: b, name: name, id: null, toggle: opt && opt.toggle, look: opt && opt.look });
    }
    if (shooter) {
      addButton('射擊', 'fire', 26, 34, 92, { look: true }); addButton('瞄準', 'aim', 132, 26, 62, { toggle: true });
      addButton('換彈', 'reload', 40, 142, 58); addButton('跳', 'jump', 120, 104, 58);
    } else {
      addButton('輕', 'light', 30, 40, 88); addButton('重', 'heavy', 132, 26, 68);
      addButton('跳', 'jump', 34, 144, 60); addButton('防', 'guard', 112, 112, 60); addButton('閃', 'dodge', 196, 76, 54);
    }
    var stickId = null, stickX = 0, stickY = 0, lookId = null, lookPX = 0, lookPY = 0, btnLook = {};
    function findButton(t) { for (var i = 0; i < buttons.length; i++) if (buttons[i].el === t) return buttons[i]; return null; }
    function setBtn(b, on) {
      b.el.style.background = on ? 'rgba(255,255,255,.42)' : 'rgba(20,24,30,.42)';
      if (on) touchHeld |= BTN[b.name]; else touchHeld &= ~BTN[b.name];
    }
    function tstart(e) {
      if (!active) return;
      S.touch = true;
      var r = root.getBoundingClientRect();
      for (var i = 0; i < e.changedTouches.length; i++) {
        var t = e.changedTouches[i], x = t.clientX - r.left, y = t.clientY - r.top, b = findButton(t.target);
        if (b) {
          if (b.toggle) { aimToggle = !aimToggle; setBtn(b, aimToggle); press(b.name); }
          else { b.id = t.identifier; setBtn(b, true); press(b.name); if (b.look) btnLook[t.identifier] = { x: t.clientX, y: t.clientY }; }
        } else if (x < r.width * 0.45 && stickId === null) {
          stickId = t.identifier; stickX = x; stickY = y;
          stickBase.style.left = stickKnob.style.left = x + 'px'; stickBase.style.top = stickKnob.style.top = y + 'px';
          stickBase.style.display = stickKnob.style.display = 'block';
        } else if (lookId === null) { lookId = t.identifier; lookPX = t.clientX; lookPY = t.clientY; }
      }
      e.preventDefault();
    }
    function tmove(e) {
      var r = root.getBoundingClientRect();
      for (var i = 0; i < e.changedTouches.length; i++) {
        var t = e.changedTouches[i], k = 0.0062 * sens * (aimToggle ? 0.5 : 1);
        if (t.identifier === stickId) {
          var dx = t.clientX - r.left - stickX, dy = t.clientY - r.top - stickY, d = Math.sqrt(dx * dx + dy * dy), m = 56;
          if (d > m) { dx *= m / d; dy *= m / d; }
          stickKnob.style.left = (stickX + dx) + 'px'; stickKnob.style.top = (stickY + dy) + 'px';
          S.tx = dx / m; S.ty = -dy / m; S.tsprint = d > m * 1.5;
        } else if (t.identifier === lookId) { S.lookX += (t.clientX - lookPX) * k; S.lookY -= (t.clientY - lookPY) * k; lookPX = t.clientX; lookPY = t.clientY; }
        else if (btnLook[t.identifier]) { var o = btnLook[t.identifier]; S.lookX += (t.clientX - o.x) * k; S.lookY -= (t.clientY - o.y) * k; o.x = t.clientX; o.y = t.clientY; }
      }
      e.preventDefault();
    }
    function tend(e) {
      for (var i = 0; i < e.changedTouches.length; i++) {
        var t = e.changedTouches[i];
        if (t.identifier === stickId) { stickId = null; S.tx = S.ty = 0; S.tsprint = false; stickBase.style.display = stickKnob.style.display = 'none'; }
        else if (t.identifier === lookId) lookId = null;
        delete btnLook[t.identifier];
        for (var k = 0; k < buttons.length; k++) if (buttons[k].id === t.identifier) { buttons[k].id = null; setBtn(buttons[k], false); }
      }
      e.preventDefault();
    }
    ui.addEventListener('touchstart', tstart, { passive: false }); ui.addEventListener('touchmove', tmove, { passive: false });
    ui.addEventListener('touchend', tend, { passive: false }); ui.addEventListener('touchcancel', tend, { passive: false });
    S.tx = S.ty = 0; S.tsprint = false;

    function gamepad(dt) {
      var pads = navigator.getGamepads ? navigator.getGamepads() : [], p = null;
      for (var i = 0; i < pads.length; i++) if (pads[i] && pads[i].connected && pads[i].mapping === 'standard') { p = pads[i]; break; }
      padHeld = 0;
      if (!p) return [0, 0];
      var dz = function (v) { return Math.abs(v) < 0.16 ? 0 : (v - Math.sign(v) * 0.16) / 0.84; };
      var b = function (i) { return p.buttons[i] && (p.buttons[i].pressed || p.buttons[i].value > 0.4); };
      S.lookX += dz(p.axes[2]) * 2.6 * dt * sens; S.lookY -= dz(p.axes[3]) * 1.8 * dt * sens;
      if (b(0)) padHeld |= BTN.jump;
      if (b(1)) padHeld |= BTN.dodge;
      if (b(2)) padHeld |= shooter ? BTN.reload : BTN.light;
      if (b(3)) padHeld |= shooter ? BTN.use : BTN.heavy;
      if (b(4)) padHeld |= BTN.guard;
      if (b(5)) padHeld |= BTN.special;
      if (b(6)) padHeld |= BTN.aim;
      if (b(7)) padHeld |= shooter ? BTN.fire : BTN.light;
      if (b(10)) padHeld |= BTN.sprint;
      S.pressed |= padHeld & ~padPrev; padPrev = padHeld;
      return [dz(p.axes[0]), -dz(p.axes[1])];
    }
    return {
      state: S,
      lock: lock,
      setActive: function (on) { active = on; if (!on) { keys = {}; mouseHeld = 0; dirs.up = dirs.down = dirs.left = dirs.right = 0; } },
      showTouch: function (on) { ui.style.display = on ? 'block' : 'none'; },
      inject: function (name) { press(name); },                    // 測試與自訂按鈕用
      // 每格呼叫一次：回傳 [mx, my, lookX, lookY, held, pressed]
      poll: function (dt) {
        var g = gamepad(dt), mx = dirs.right - dirs.left + S.tx + g[0], my = dirs.up - dirs.down + S.ty + g[1];
        var l = Math.sqrt(mx * mx + my * my); if (l > 1) { mx /= l; my /= l; }
        var held = mouseHeld | touchHeld | padHeld;
        for (var k in keys) held |= BTN[k] || 0;
        if (S.tsprint) held |= BTN.sprint;
        S.aiming = (held & BTN.aim) !== 0;
        var r = [mx, my, S.lookX, S.lookY, held, S.pressed];
        S.lookX = S.lookY = 0; S.pressed = 0;
        return r;
      }
    };
  }

  // ------------------------------------------------------------------ 介面（DOM）
  function makeHud(root, info) {
    var font = 'system-ui,-apple-system,"Noto Sans TC","PingFang TC","Microsoft JhengHei",sans-serif';
    var serif = '"Noto Serif TC","Noto Serif CJK TC","Source Han Serif TC","Songti TC","PMingLiU",Georgia,"Times New Roman",serif';      // 數字與招式名：襯線體，有就用，沒有就退回系統的
    var calm = global.matchMedia && global.matchMedia('(prefers-reduced-motion: reduce)').matches;
    var layer = el('div', 'position:absolute;inset:0;pointer-events:none;color:#fff;font:14px ' + font + ';text-shadow:0 1px 3px rgba(0,0,0,.85);z-index:2;overflow:hidden');
    root.appendChild(layer);
    var flash = el('div', 'position:absolute;inset:0;opacity:0;background:radial-gradient(ellipse at center,rgba(160,0,0,0) 45%,rgba(190,10,10,.75) 100%)');
    var hpBox = el('div', 'position:absolute;left:18px;bottom:20px;width:min(42vw,240px);height:14px;border:1px solid rgba(255,255,255,.6);background:rgba(0,0,0,.45);border-radius:3px;overflow:hidden');
    var hpBar = el('div', 'height:100%;width:100%;background:linear-gradient(#7fe07a,#2f9e3a);transform-origin:0 50%');
    hpBox.appendChild(hpBar);
    var obj = el('div', 'position:absolute;left:18px;top:10px;font-size:15px;font-weight:600;letter-spacing:.08em;white-space:nowrap');
    obj.appendChild(el('span', 'font:900 clamp(26px,5.2vw,38px) ' + serif + ';font-variant-numeric:tabular-nums;color:#fff3d6;margin-right:8px;vertical-align:-3px'));
    obj.appendChild(el('span', 'opacity:.92'));
    var timer = el('div', 'position:absolute;left:50%;top:12px;transform:translateX(-50%);font-size:20px;font-weight:700;font-variant-numeric:tabular-nums');
    var combo = el('div', 'position:absolute;right:24px;top:29%;text-align:right;white-space:nowrap;opacity:0;transition:opacity .25s;color:#f6dc9a;text-shadow:0 2px 0 rgba(70,24,0,.6),0 0 14px rgba(0,0,0,.65)');
    combo.appendChild(el('span', 'display:inline-block;transform-origin:100% 80%;font:italic 900 clamp(42px,9vw,72px) ' + serif + ';line-height:1;font-variant-numeric:tabular-nums'));
    combo.appendChild(el('span', 'font:700 clamp(15px,3vw,20px) ' + serif + ';margin-left:7px;letter-spacing:.14em')).textContent = '連擊';
    // 正在出的招式：下方中間，「C3　震地破防」，底下一排是按出這一招的順序（L 輕、R 重）
    var move = el('div', 'position:absolute;left:50%;bottom:15%;transform:translateX(-50%);white-space:nowrap;text-align:center;opacity:0;transition:opacity .22s');
    move.appendChild(el('span', 'display:inline-block;font:700 14px ' + font + ';padding:2px 8px;margin-right:10px;border-radius:3px;background:#b3261e;color:#fff;vertical-align:5px;text-shadow:none'));
    move.appendChild(el('span', 'font:900 clamp(22px,4.6vw,32px) ' + serif + ';letter-spacing:.14em;color:#fff3d6;text-shadow:0 2px 0 rgba(70,24,0,.6),0 0 12px rgba(0,0,0,.7)'));
    var moveKeys = move.appendChild(el('div', 'margin-top:7px;line-height:0'));
    var ammo = el('div', 'position:absolute;right:22px;bottom:22px;font-size:26px;font-weight:700;font-variant-numeric:tabular-nums;display:none');
    var cross = el('div', 'position:absolute;left:50%;top:50%;width:22px;height:22px;margin:-11px 0 0 -11px;display:none');
    cross.innerHTML = '<div style="position:absolute;left:10px;top:0;width:2px;height:7px;background:#fff;opacity:.85"></div><div style="position:absolute;left:10px;bottom:0;width:2px;height:7px;background:#fff;opacity:.85"></div>' +
      '<div style="position:absolute;top:10px;left:0;height:2px;width:7px;background:#fff;opacity:.85"></div><div style="position:absolute;top:10px;right:0;height:2px;width:7px;background:#fff;opacity:.85"></div>';
    var hit = el('div', 'position:absolute;left:50%;top:50%;width:26px;height:26px;margin:-13px 0 0 -13px;opacity:0;transform:rotate(45deg)');
    hit.innerHTML = '<div style="position:absolute;left:12px;top:0;width:2px;height:8px;background:#ffd24a"></div><div style="position:absolute;left:12px;bottom:0;width:2px;height:8px;background:#ffd24a"></div>' +
      '<div style="position:absolute;top:12px;left:0;height:2px;width:8px;background:#ffd24a"></div><div style="position:absolute;top:12px;right:0;height:2px;width:8px;background:#ffd24a"></div>';
    var banner = el('div', 'position:absolute;left:50%;top:22%;transform:translateX(-50%);font-size:28px;font-weight:800;letter-spacing:.2em;opacity:0;transition:opacity .4s');
    var debug = el('div', 'position:absolute;left:18px;top:44px;font:11px ui-monospace,monospace;opacity:.8;white-space:pre;display:none');
    [flash, hpBox, obj, timer, combo, move, ammo, cross, hit, banner, debug].forEach(function (e) { layer.appendChild(e); });

    // 蓋在最上面的畫面：載入、開始、暫停、結算
    var cover = el('div', 'position:absolute;inset:0;display:flex;flex-direction:column;align-items:center;justify-content:center;gap:14px;background:rgba(6,8,12,.72);color:#fff;font:15px ' + font + ';text-align:center;z-index:5;padding:24px;box-sizing:border-box');
    var cTitle = el('div', 'font:900 clamp(30px,6.4vw,52px) ' + serif + ';letter-spacing:.16em;text-shadow:0 3px 0 rgba(0,0,0,.45)');
    var cText = el('div', 'max-width:560px;line-height:1.75;opacity:.9;white-space:pre-line');
    var cBarBox = el('div', 'width:min(70vw,320px);height:6px;background:rgba(255,255,255,.18);border-radius:3px;overflow:hidden');
    var cBar = el('div', 'height:100%;width:0;background:#e9c46a;transition:width .15s');
    cBarBox.appendChild(cBar);
    var cBtn = el('button', 'pointer-events:auto;font:600 17px ' + font + ';padding:12px 34px;border-radius:6px;border:1px solid rgba(255,255,255,.7);background:rgba(255,255,255,.14);color:#fff;cursor:pointer');
    var cPick = el('div', 'display:none;flex-wrap:wrap;justify-content:center;gap:8px;max-width:640px;pointer-events:auto');
    [cTitle, cText, cPick, cBarBox, cBtn].forEach(function (e) { cover.appendChild(e); });
    var moves = el('div', 'position:absolute;left:18px;top:74px;max-width:min(430px,78vw);max-height:calc(100% - 150px);overflow:hidden;padding:12px 16px;border-radius:8px;background:rgba(6,8,12,.72);color:#fff;font:13px ' + font + ';line-height:1.7;display:none;white-space:pre-line;z-index:3');
    var heroTag = el('div', 'pointer-events:auto;cursor:pointer;position:absolute;left:18px;bottom:40px;font:600 14px ' + font + ';letter-spacing:.1em;text-shadow:0 1px 3px #000;display:none');
    layer.appendChild(moves); layer.appendChild(heroTag);
    var onHeroTag = null; heroTag.addEventListener('click', function (e) { e.stopPropagation(); if (onHeroTag) onHeroTag(); });
    root.appendChild(cover);
    var prev = {}, bannerT = 0, comboT = 0, moveT = 0, onButton = null;
    cBtn.addEventListener('click', function (e) { e.stopPropagation(); if (onButton) onButton(); });
    cover.addEventListener('click', function (e) { if (cPick.contains(e.target)) return; if (onButton && cBtn.style.display !== 'none') onButton(); });
    function set(e, k, v) { if (prev[k] !== v) { prev[k] = v; e.textContent = v; } }
    function fmtTime(s) { s = Math.max(0, Math.ceil(s)); var m = (s / 60) | 0, r = s % 60; return (m < 10 ? '0' : '') + m + ':' + (r < 10 ? '0' : '') + r; }
    return {
      layer: layer,
      cover: function (title, text, bar, button, fn) {
        cover.style.display = 'flex';
        cTitle.textContent = title || ''; cText.textContent = text || ''; cPick.style.display = 'none';
        cBarBox.style.display = bar == null ? 'none' : 'block'; if (bar != null) cBar.style.width = Math.round(clamp(bar, 0, 1) * 100) + '%';
        cBtn.style.display = button ? 'inline-block' : 'none'; cBtn.textContent = button || '';
        onButton = fn || null;
      },
      uncover: function () { cover.style.display = 'none'; onButton = null; cPick.style.display = 'none'; },
      // 選角：list＝[{label, role, tip, color}]，cur＝現在第幾位，fn(k)＝選了第 k 位；list 是空的就收起來
      picker: function (list, cur, fn) {
        cPick.textContent = ''; cPick.style.display = list && list.length > 1 ? 'flex' : 'none';
        (list || []).forEach(function (hh, k) {
          var on = k === cur, b = el('button', 'font:600 14px ' + font + ';min-width:104px;padding:9px 10px;border-radius:6px;cursor:pointer;color:#fff;text-align:center;border:1px solid ' + (on ? hh.color : 'rgba(255,255,255,.3)') + ';background:' + (on ? 'rgba(255,255,255,.2)' : 'rgba(255,255,255,.06)'));
          b.innerHTML = '<div style="font-size:16px;letter-spacing:.14em"></div><div style="font-size:11px;font-weight:400;opacity:.8;margin-top:2px"></div>';
          b.firstChild.textContent = (k + 1) + '　' + hh.label; b.firstChild.style.color = hh.color; b.lastChild.textContent = hh.role;
          b.addEventListener('click', function (e) { e.stopPropagation(); fn(k); });
          cPick.appendChild(b);
        });
      },
      setHero: function (hh) { heroTag.style.display = hh ? 'block' : 'none'; if (hh) { heroTag.textContent = hh.label + '　' + hh.role; heroTag.style.color = hh.color; } },
      onHeroTag: function (fn) { onHeroTag = fn; },
      showMoves: function (text) { moves.style.display = text ? 'block' : 'none'; moves.textContent = text || ''; },
      movesShown: function () { return moves.style.display !== 'none'; },
      covered: function () { return cover.style.display !== 'none'; },
      setText: function (t) { cText.textContent = t || ''; },
      banner: function (text) { banner.textContent = text; banner.style.opacity = 1; bannerT = 2.2; },
      // 招式名：tag＝「C3」這種標籤，title＝招式的名字；hold＝還在出招（出完再留一下才淡掉）
      move: function (tag, title, hold, keys) {
        if (title) {
          set(move.firstChild, 'mvTag', tag || ''); move.firstChild.style.display = tag ? 'inline-block' : 'none'; set(move.children[1], 'mvTitle', title);
          keys = keys || '';
          if (prev.mvKeys !== keys) {
            prev.mvKeys = keys;
            while (moveKeys.firstChild) moveKeys.removeChild(moveKeys.firstChild);
            for (var i = 0; i < keys.length; i++) {
              var heavy = keys.charAt(i) === 'R';
              moveKeys.appendChild(el('span', 'display:inline-block;width:17px;height:17px;margin:0 2px;border-radius:50%;font:700 11px/17px ' + font + ';box-shadow:0 1px 3px rgba(0,0,0,.55);' +
                (heavy ? 'background:#b3261e;color:#fff' : 'background:#f3e7c9;color:#3a2a14'))).textContent = keys.charAt(i);
            }
          }
          move.style.opacity = 1; moveT = 0.7;
        }
        else if (hold) moveT = 0.7;
      },
      setInfo: function (i) {
        info = i; cross.style.display = i.shooter ? 'block' : 'none'; ammo.style.display = i.shooter ? 'block' : 'none';
        if (i.shooter) {          // 射擊遊戲的連擊數不搶戲：白色小字（金色大字是給近戰用的）
          combo.style.cssText += ';color:#fff;text-shadow:0 1px 4px rgba(0,0,0,.7);top:34%;right:22px';
          combo.firstChild.style.font = combo.lastChild.style.font = 'italic 800 30px ' + font; combo.lastChild.style.letterSpacing = '0';
        }
      },
      showDebug: function (on) { debug.style.display = on ? 'block' : 'none'; },
      // 觸控模式：右下角是按鈕，彈藥數改放到左下角血條上面
      setTouch: function (on) { move.style.bottom = on ? '27%' : '15%'; heroTag.style.bottom = on ? '64px' : '40px'; ammo.style.right = on ? 'auto' : '22px'; ammo.style.left = on ? '18px' : 'auto'; ammo.style.bottom = on ? '42px' : '22px'; },
      update: function (h, dt, dbgText) {
        var hp = clamp(h[HUD.hp], 0, 1), k = Math.round(hp * 200);
        if (prev.hp !== k) { prev.hp = k; hpBar.style.transform = 'scaleX(' + hp.toFixed(3) + ')'; hpBar.style.background = hp < 0.3 ? 'linear-gradient(#ff8a6a,#c0392b)' : 'linear-gradient(#7fe07a,#2f9e3a)'; }
        var o = h[HUD.objective] | 0, kills = h[HUD.kills] | 0, goal = h[HUD.goal] | 0, alive = h[HUD.alive] | 0;
        set(obj.firstChild, 'objN', String(o === 2 ? alive : kills));
        set(obj.lastChild, 'objL', o === 3 ? '擊破' : o === 1 ? '擊破　撐到時間結束' : o === 2 ? '個敵人還在' : '/ ' + goal + '　擊破');
        var tl = h[HUD.timeLimit];
        set(timer, 'timer', tl > 0 ? fmtTime(tl - h[HUD.time]) : '');
        var c = h[HUD.combo] | 0;
        if (c >= 3) {
          if (prev.combo !== c) {
            var cn = combo.firstChild, up = c > (prev.combo | 0);
            prev.combo = c; cn.textContent = c;
            if (up && !calm) { cn.style.transition = 'none'; cn.style.transform = 'scale(1.32)'; void cn.offsetWidth; cn.style.transition = 'transform .2s ease-out'; cn.style.transform = 'scale(1)'; }      // 數字跳一下
          }
          combo.style.opacity = 1; comboT = 0.3;
        } else if (comboT > 0) { comboT -= dt; if (comboT <= 0) { combo.style.opacity = 0; prev.combo = 0; } }
        if (moveT > 0) { moveT -= dt; if (moveT <= 0) move.style.opacity = 0; }
        if (info && info.shooter) {
          set(ammo, 'ammo', h[HUD.reloading] > 0.5 ? '換彈中…' : (h[HUD.ammo] | 0) + ' / ' + (h[HUD.mag] | 0));
          var a = clamp(h[HUD.aim], 0, 1), sc = (1 - a * 0.45).toFixed(2);
          if (prev.cross !== sc) { prev.cross = sc; cross.style.transform = 'scale(' + sc + ')'; }
        }
        var hm = h[HUD.hitMarker], df = h[HUD.damageFlash];
        hit.style.opacity = hm > 0.02 ? Math.min(1, hm * 1.4).toFixed(2) : 0;
        flash.style.opacity = df > 0.02 ? Math.min(1, df).toFixed(2) : 0;
        if (bannerT > 0) { bannerT -= dt; if (bannerT <= 0) banner.style.opacity = 0; }
        if (dbgText != null && debug.style.display !== 'none') debug.textContent = dbgText;
      }
    };
  }

  // ------------------------------------------------------------------ 世界串流：引擎要節點 → 去抓 → 交回去
  // source：{mode:'service', url:'/world'}　後端服務，GET url/node/L/X/Z 回一塊節點的位元組
  //         {mode:'regions', url:'world/'}  預先烘好的區域檔 url/rL_X_Z.json（一個檔案 8×8 塊，內容是 base64）
  function makeStreamer(source, deliver) {
    var regions = {}, inflight = 0, queue = [], RS = source.regionSize || 8;
    function region(level, rx, rz) {
      var key = level + '_' + rx + '_' + rz;
      if (!regions[key]) {
        regions[key] = fetch(source.url.replace(/\/?$/, '/') + 'r' + key + '.json').then(function (r) { return r.ok ? r.json() : { nodes: {} }; }).catch(function () { return null; });
      }
      return regions[key];
    }
    function pump() {
      while (inflight < (source.parallel || 6) && queue.length) (function (q) {
        inflight++;
        var done = function (bytes) { inflight--; deliver(q[0], q[1], q[2], bytes); pump(); };
        if (source.mode === 'regions') {
          region(q[0], Math.floor(q[1] / RS), Math.floor(q[2] / RS)).then(function (r) {
            if (r === null) { delete regions[q[0] + '_' + Math.floor(q[1] / RS) + '_' + Math.floor(q[2] / RS)]; done(null); return; }
            var s = r.nodes && r.nodes[q[1] + ',' + q[2]];
            done(s ? b64ToBytes(s) : null);
          });
        } else {
          fetch(source.url.replace(/\/$/, '') + '/node/' + q[0] + '/' + q[1] + '/' + q[2]).then(function (r) { return r.ok ? r.arrayBuffer() : null; })
            .then(function (b) { done(b ? new Uint8Array(b) : null); }).catch(function () { done(null); });
        }
      })(queue.shift());
    }
    return { request: function (level, nx, nz) { queue.push([level, nx, nz]); pump(); } };
  }

  // ------------------------------------------------------------------ 開始
  function pickTier(opts, gl, software) {
    var q = opts.quality;
    try { var m = /[?&]q=(low|medium|high|ultra|[0-3])\b/.exec(global.location.search || ''); if (m) q = m[1]; } catch (e) {}
    var names = { low: 0, medium: 1, high: 2, ultra: 3 };
    if (q != null && q !== 'auto') return { tier: typeof q === 'number' ? q : (q in names ? names[q] : parseInt(q, 10) || 0), fixed: true };
    if (software) return { tier: 0, fixed: false };
    var mobile = /Android|iPhone|iPad|Mobile/i.test(navigator.userAgent || '') || (navigator.maxTouchPoints > 1 && Math.min(screen.width, screen.height) < 820);
    return { tier: mobile ? 1 : 2, fixed: false };
  }

  async function start(opts) {
    opts = opts || {};
    var mount = opts.mount || document.body;
    var root = el('div', 'position:relative;width:100%;height:100%;overflow:hidden;background:#000;touch-action:none;user-select:none;-webkit-user-select:none');
    var canvas = el('canvas', 'position:absolute;inset:0;width:100%;height:100%;display:block;outline:none');
    canvas.tabIndex = 0;
    root.appendChild(canvas); mount.appendChild(root);
    var hud = makeHud(root, null);
    var log = opts.log || function (kind, text) { (kind === 'error' ? console.error : console.log)('[mooso] ' + text); };
    var fatal = function (msg) { hud.cover('沒辦法開始', msg, null, null); log('error', msg); throw new Error(msg); };
    hud.cover(opts.title || '', '載入引擎…', 0.02, null);
    await nextFrame();

    // --- WebGL2
    var glOpts = { antialias: false, alpha: false, depth: false, stencil: false, powerPreference: 'high-performance', preserveDrawingBuffer: !!opts.preserveDrawingBuffer, desynchronized: false };
    var gl = canvas.getContext('webgl2', glOpts);
    if (!gl) fatal('這個瀏覽器或裝置沒有 WebGL2，沒辦法顯示 3D 畫面。');
    var floatTargets = !!gl.getExtension('EXT_color_buffer_float');
    var floatLinear = !!gl.getExtension('OES_texture_float_linear');
    gl.getExtension('EXT_float_blend');
    var dbg = gl.getExtension('WEBGL_debug_renderer_info');
    var renderer = String(dbg ? gl.getParameter(dbg.UNMASKED_RENDERER_WEBGL) : gl.getParameter(gl.RENDERER));
    var software = /swiftshader|llvmpipe|software|basic render/i.test(renderer);
    var pick = pickTier(opts, gl, software), tier = clamp(pick.tier, 0, 3);
    function reload() { if (typeof opts.reload === 'function') opts.reload(); else global.location.reload(); }
    // 繪圖裝置被系統收回：等 5 秒看它會不會自己回來；回不來（或回來了但資源都沒了）就請玩家重新載入
    canvas.addEventListener('webglcontextlost', function (e) { e.preventDefault(); running = false; hud.cover('畫面中斷了', '繪圖裝置被系統收回（通常是切到別的分頁太久）。', null, '重新載入', reload); });

    // --- 引擎
    var memRef = { memory: null }, streamer = null, X = null;
    var imports = {
      gl: makeGL(gl, memRef),
      wasi_snapshot_preview1: makeWasi(memRef, log),
      mooso: { request_node: function (level, nx, nz) { if (streamer) streamer.request(level, nx, nz); } }
    };
    var bytes = opts.wasm;
    try {
      if (bytes == null && global.MOOSO_WASM) bytes = b64ToBytes(global.MOOSO_WASM);
      if (typeof bytes === 'string') { var resp = await fetch(bytes); if (!resp.ok) throw new Error('抓不到 ' + bytes + '（' + resp.status + '）'); bytes = await resp.arrayBuffer(); }
      if (bytes == null) throw new Error('沒有指定引擎（opts.wasm）');
      var mod = await WebAssembly.compile(bytes);
      // 引擎新增了外殼還不認得的函式時，給一個會出聲的空函式，而不是整個載不起來
      WebAssembly.Module.imports(mod).forEach(function (im) {
        if (im.kind !== 'function') return;
        var m = imports[im.module] || (imports[im.module] = {});
        if (!m[im.name]) { var warned = false; m[im.name] = function () { if (!warned) { warned = true; log('error', '外殼沒有實作 ' + im.module + '.' + im.name); } return 0; }; }
      });
      var inst = await WebAssembly.instantiate(mod, imports);
      X = inst.exports; memRef.memory = X.memory;
      if (X._initialize) X._initialize();
    } catch (e) { fatal('引擎載入失敗：' + (e && e.message || e)); }
    function cstr(p) { var u8 = new Uint8Array(X.memory.buffer), e = p; while (u8[e]) e++; return new TextDecoder().decode(u8.subarray(p, e)); }
    function withBytes(b, fn) { var p = X.mooso_alloc(b.length); new Uint8Array(X.memory.buffer).set(b, p); try { return fn(p, b.length); } finally { X.mooso_free(p); } }

    X.mooso_caps(floatTargets ? 1 : 0, floatLinear ? 1 : 0, software ? 1 : 0, gl.getParameter(gl.MAX_SAMPLES) | 0, gl.getParameter(gl.MAX_TEXTURE_SIZE) | 0);
    if (!X.mooso_init(tier)) fatal(cstr(X.mooso_error()));

    // --- 遊戲包
    hud.cover(opts.title || '', '載入遊戲…', 0.08, null);
    await nextFrame();
    var pack = opts.pack;
    try {
      if (typeof pack === 'string') { var pr = await fetch(pack); if (!pr.ok) throw new Error('抓不到 ' + pack + '（' + pr.status + '）'); pack = await pr.json(); }
    } catch (e) { fatal('遊戲包載入失敗：' + (e && e.message || e)); }
    if (!pack || typeof pack !== 'object') fatal('沒有遊戲包（opts.pack）');
    var net = opts.net || null, remote = !!net;
    var source = opts.world || pack.worldSource || null;
    if (pack.world && pack.world.stream) {
      if (!source) fatal('這個遊戲的世界要從後端抓，但沒有指定來源（opts.world）');
      streamer = makeStreamer(source, function (level, nx, nz, b) {
        if (b) withBytes(b, function (p, n) { X.mooso_deliver(level, nx, nz, p, n); }); else X.mooso_deliver(level, nx, nz, 0, -1);
      });
    }
    var ok = withBytes(new TextEncoder().encode(JSON.stringify(pack)), function (p, n) { return X.mooso_load_begin(p, n, remote ? 1 : 0); });
    if (!ok) fatal(cstr(X.mooso_error()));
    for (;;) {
      var prog = X.mooso_load_step();
      if (prog < 0) fatal(cstr(X.mooso_error()));
      hud.cover(pack.title || '', '正在生成人物與動作…', 0.1 + prog * 0.8, null);
      if (prog >= 1) break;
      await nextFrame();
    }
    var info = JSON.parse(cstr(X.mooso_info()));
    hud.setInfo(info);
    document.title = opts.pageTitle || info.title || document.title;

    // --- 輸入、音效
    var audio = makeAudio();
    var paused = false, running = true, begun = false, ended = false, result = null, resultNote = '';
    function showResult() {
      if (!result || !ended) return;
      var txt = '擊破 ' + result.kills + '　時間 ' + result.time + ' 秒' + (resultNote ? '\n\n' + resultNote : '');
      hud.cover(result.won ? '勝利' : '敗北', txt, null, remote ? null : '再來一次', function () { api.restart(); begin(); });
    }
    var input = makeInput(root, canvas, {
      shooter: info.shooter, keys: (pack.controls || {}).keys, sensitivity: opts.sensitivity,
      onUnlock: function () { if (begun && !ended && !input.state.touch && !api.bot) pause(); },
      onLock: function () { if (paused) resume(); }
    });
    // 觸控模式：手機平板一開始就是；有觸控螢幕的電腦，手指第一次碰到畫面時才切過去
    var touchDevice = ('ontouchstart' in global) && navigator.maxTouchPoints > 0 && !/Windows NT|Macintosh|X11/.test(navigator.userAgent || '') || opts.touch === true;
    root.addEventListener('pointerdown', function (e) {
      if (e.pointerType !== 'touch' || touchDevice) return;
      touchDevice = true;
      hud.setTouch(true);
      if (begun && !ended) input.showTouch(true);
    }, true);
    // 可以選的角色：名字、定位、招式表，從遊戲包的 archetypes 讀
    var heroes = (info.heroes || []).map(function (name) {
      var a = (pack.archetypes || []).filter(function (x) { return x.name === name; })[0] || {}, mv = a.moves || {}, lines = [];
      (a.heavy || []).forEach(function (c, i) {
        var keys = new Array(i + 1).join('輕 ') + '重', id = c, guard = 0;
        while (id && mv[id] && guard++ < 6) { lines.push(keys + '　' + (mv[id].title || id) + (mv[id].note ? '：' + mv[id].note : '')); keys = keys.replace(/[輕重 ]/g, '　').slice(0, -1) + '＋重'; id = mv[id].next; }
      });
      var tags = {};
      (a.heavy || []).forEach(function (c, i) {          // 第 i 招重攻擊＝先按 i 下輕攻擊再按重；next 接下去的每一段再多按一下重
        var id = c, guard = 0, keys = new Array(i + 1).join('L') + 'R';
        while (id && mv[id] && guard++ < 6) { if (mv[id].title && !tags[id]) tags[id] = { tag: 'C' + (i + 1), title: mv[id].title, keys: keys }; keys += 'R'; id = mv[id].next; }
      });
      return { name: name, label: a.label || name, role: a.role || '', tip: a.tip || '', color: a.trail || '#fff', moves: lines.join('\n'), tags: tags };
    });
    if (!heroes.some(function (hh) { return hh.role || hh.moves; }) || heroes.every(function (hh) { return !hh.role; }) && heroes.length < 2) heroes = [];      // 沒有寫 label／role 的遊戲包照舊
    var heroK = info.hero | 0, lastMove = '';
    function movesText() { var hh = heroes[heroK]; return hh ? hh.label + '　' + hh.role + '\n' + hh.moves + '\n\n' + (touchDevice ? '' : 'Tab 收起　') + (heroes.length > 1 ? '數字鍵 1–' + heroes.length + ' 換人' : '') : ''; }
    function setHero(k) {
      if (!(k >= 0 && k < heroes.length)) return;
      heroK = k; X.mooso_set(7, k); api.hero = k; hud.setHero(heroes[k]);
      if (hud.movesShown()) hud.showMoves(movesText());
      if (hud.covered() && !ended) { hud.picker(heroes, heroK, setHero); hud.setText(hint()); } else if (begun) hud.banner(heroes[k].label);
    }
    if (heroes.length) hud.setHero(heroes[heroK]);
    hud.onHeroTag(function () { if (touchDevice) pause(); else if (begun) hud.showMoves(hud.movesShown() ? '' : movesText()); });
    global.addEventListener('keydown', function (e) {
      if (!heroes.length || ended || remote) return;
      var m = /^(?:Digit|Numpad)([1-9])$/.exec(e.code);
      if (m && +m[1] <= heroes.length && heroes.length > 1) { setHero(+m[1] - 1); e.preventDefault(); }
      else if (e.code === 'Tab') { e.preventDefault(); if (begun) hud.showMoves(hud.movesShown() ? '' : movesText()); }
    });
    function heroHint() {
      var hh = heroes[heroK], t = hh ? hh.label + '：' + hh.tip + '\n' : '';
      if (touchDevice) return t + '左邊拖曳移動（推到底衝刺），右邊拖曳轉鏡頭\n點左下角的名字可以換人、看招式' + (begun && hh ? '\n\n' + hh.moves : '');
      var km = (pack.controls || {}).keys || {}, guard = km.ShiftLeft === 'guard' ? 'Shift' : 'F';
      return t + 'WASD 移動　滑鼠轉鏡頭　左鍵輕攻擊　右鍵重攻擊\n' + (info.jumpSprint ? '空白鍵跳（移動中按住＝衝鋒）　' + guard + ' 防禦' : '空白鍵跳　Shift 衝刺　' + guard + ' 防禦　Q 閃避') +
        '\n' + (heroes.length > 1 ? '數字鍵 1–' + heroes.length + ' 換人　' : '') + 'Tab 招式表　Esc 暫停';
    }
    function hint() {
      if (heroes.length) return heroHint();
      if (touchDevice) return info.shooter ? '左邊拖曳移動，右邊拖曳轉向\n按住「射擊」開火，「瞄準」可以縮小準星' : '左邊拖曳移動（推到底衝刺），右邊拖曳轉鏡頭\n輕 → 輕 → 重 可以接出不同的招式';
      return info.shooter ? 'WASD 移動　滑鼠轉向　左鍵射擊　右鍵瞄準\nR 換彈　空白鍵跳　Shift 衝刺　Esc 暫停'
        : 'WASD 移動　滑鼠轉鏡頭　左鍵輕攻擊　右鍵重攻擊\n空白鍵跳　Shift 衝刺　F 防禦　Q 閃避　E 特殊技　Esc 暫停';
    }
    function pause() { if (!begun || ended) return; paused = true; input.setActive(false); hud.cover('暫停', hint(), null, '繼續', function () { input.lock(); if (touchDevice || !canvas.requestPointerLock) resume(); }); if (!remote) hud.picker(heroes, heroK, setHero); }
    function resume() { paused = false; input.setActive(true); hud.uncover(); audio.resume(); canvas.focus(); }
    function begin() {
      // 標題畫面後面的場景是活的（敵人會走過來打人、時間在跑），按下開始才從頭算一局：滿血、時間歸零
      if (!remote && !begun) X.mooso_set(2, 0);
      begun = true; paused = false; ended = false;
      audio.resume(); hud.uncover(); input.setActive(true); input.showTouch(touchDevice); hud.setTouch(touchDevice);
      if (!touchDevice) input.lock();
      canvas.focus();
      if (netApi) netApi.start();
    }

    // --- 連線（選用）
    var netApi = null;
    if (net && net.mode === 'ws') netApi = makeWsNet(net, X, withBytes, log, info, function (text) { hud.banner(text); });
    else if (net && typeof net.connect === 'function') netApi = net.connect({ exports: X, withBytes: withBytes, info: info, log: log });   // 自訂傳輸（Nomen Land 用這個）

    // --- 每格
    var api = {
      version: VERSION, info: info, exports: X, canvas: canvas, gl: gl, renderer: renderer, tier: tier, scale: 1, bot: false, fps: 0, frames: 0, hud: null, stats: null,
      begin: begin, pause: pause, resume: resume,
      setQuality: function (t) { tier = clamp(t | 0, 0, 3); api.tier = tier; X.mooso_set(0, tier); },
      setBot: function (on) { api.bot = !!on; X.mooso_set(1, on ? 1 : 0); },
      restart: function () { X.mooso_set(2, 0); ended = false; result = null; api.result = null; hud.uncover(); input.setActive(true); },
      press: function (name) { input.inject(name); },
      // 結算畫面底下多顯示幾行字（排行榜）；結算畫面正開著的話立刻更新
      setResultNote: function (text) { resultNote = String(text || ''); if (ended && hud.covered()) showResult(); },
      result: null,
      audio: audio, input: input, hudUi: hud, error: null, glErrors: 0
    };
    var lastT = performance.now(), slow = 0, fast = 0, fpsT = 0, fpsN = 0, cssW = 0, cssH = 0, dprCap = opts.maxPixelRatio || 2;
    var showDebug = false;
    try { showDebug = /[?&]debug=1\b/.test(global.location.search || ''); } catch (e) {}
    hud.showDebug(showDebug || !!opts.debug);
    function resize() {
      var r = root.getBoundingClientRect(), dpr = Math.min(global.devicePixelRatio || 1, dprCap) * api.scale;
      cssW = r.width; cssH = r.height;
      var w = Math.max(2, Math.round(cssW * dpr)), h = Math.max(2, Math.round(cssH * dpr));
      if (canvas.width !== w || canvas.height !== h) { canvas.width = w; canvas.height = h; }
    }
    function adapt(ms) {
      // 連續慢：先降解析度，再降畫質；連續很快且之前降過：慢慢加回來
      if (pick.fixed || opts.adaptive === false) return;
      if (ms > 24) { slow++; fast = 0; } else if (ms < 13) { fast++; slow = Math.max(0, slow - 1); } else { slow = Math.max(0, slow - 1); fast = 0; }
      if (slow > 45) {
        slow = 0;
        if (api.scale > 0.72) api.scale = Math.max(0.7, api.scale - 0.15);
        else if (tier > 0) { api.setQuality(tier - 1); api.scale = 0.85; log('log', '畫面太慢，畫質降到第 ' + tier + ' 級'); }
      } else if (fast > 600 && api.scale < 1) { fast = 0; api.scale = Math.min(1, api.scale + 0.15); }
    }
    function frame(now) {
      if (!running) return;
      requestAnimationFrame(frame);
      var dt = Math.min(0.1, Math.max(0, (now - lastT) / 1000)); lastT = now;
      resize();
      var stopped = paused || (!begun && !api.bot);
      var p = input.poll(dt);
      if (stopped) X.mooso_input(0, 0, 0, 0, 0, 0); else X.mooso_input(p[0], p[1], p[2], p[3], p[4], p[5]);
      try { X.mooso_frame(paused && !remote ? 0 : dt, canvas.width, canvas.height); }
      catch (e) { running = false; api.error = String(e && e.message || e); hud.cover('出錯了', api.error, null, '重新載入', reload); log('error', api.error); return; }
      var mem = X.memory.buffer;
      var h = new Float32Array(mem, X.mooso_hud(), 18), st = new Float32Array(mem, X.mooso_stats(), 19);
      api.hud = h; api.stats = st; api.frames++;
      if (X.mooso_move && heroes.length) {          // 正在出的招式：有名字的重攻擊才顯示
        var mp = X.mooso_move(), mn = mp && new Uint8Array(mem, mp, 1)[0] ? cstr(mp) : '';
        if (mn !== lastMove) { lastMove = mn; var tg = mn && heroes[heroK] && heroes[heroK].tags[mn]; if (tg) hud.move(tg.tag, tg.title, false, tg.keys); }
        else if (mn && heroes[heroK] && heroes[heroK].tags[mn]) hud.move('', '', true);
      }
      var sp = X.mooso_sfx();
      if (sp) { var sf = new Float32Array(mem, sp, 1), n = sf[0] | 0; if (n) { sf = new Float32Array(mem, sp, 1 + n * 5); for (var i = 0; i < n; i++) { var o = 1 + i * 5, ty = sf[o] | 0; audio.play(ty, sf[o + 1], sf[o + 2], sf[o + 3], sf[o + 4], st[STAT.camYaw]); if (ty === 13) hud.banner('第 ' + ((h[HUD.wave] | 0) + 1) + ' 波'); } } }
      if (netApi) netApi.tick(dt);
      fpsT += dt; fpsN++;
      if (fpsT >= 0.5) { api.fps = fpsN / fpsT; fpsT = 0; fpsN = 0; }
      if (begun && !paused) adapt(dt * 1000);
      hud.update(h, dt, showDebug ? api.fps.toFixed(0) + ' fps　第 ' + tier + ' 級　' + canvas.width + '×' + canvas.height + '\n角色 ' + (st[STAT.ents] | 0) + '（畫 ' + (st[STAT.drawn] | 0) + '）　三角形 ' + ((st[STAT.tris] / 1000) | 0) + 'k　繪圖呼叫 ' + (st[STAT.draws] | 0) +
        '\n模擬 ' + st[STAT.simMs].toFixed(2) + ' ms　動畫 ' + st[STAT.animMs].toFixed(2) + ' ms　世界 ' + st[STAT.worldMs].toFixed(2) + ' ms　節點 ' + (st[STAT.nodes] | 0) + '（等 ' + (st[STAT.pending] | 0) + '）\n' + renderer : null);
      // 狀態：3 載入世界中、1 贏、2 輸
      var state = h[HUD.state] | 0;
      if (!begun && !api.bot) {
        if (state === 3) hud.cover(info.title, '正在準備場景…', 0.92 + 0.06 * h[HUD.loading], null);
        else if (!frame.offered) { frame.offered = true; hud.cover(info.title, hint(), null, touchDevice ? '開始' : '點一下開始', begin); if (!remote) hud.picker(heroes, heroK, setHero); }
      } else if ((state === 1 || state === 2) && !ended) {
        ended = true; input.setActive(false);
        if (document.exitPointerLock && document.pointerLockElement) document.exitPointerLock();
        result = { won: state === 1, kills: h[HUD.kills] | 0, time: Math.round(h[HUD.time]) };
        api.result = result;
        if (opts.onEnd) { try { opts.onEnd(result); } catch (e) { log('error', String(e)); } }
        if (!api.bot) setTimeout(showResult, 900);
      } else if (ended && remote && state === 0) {
        // 伺服器開了下一場
        ended = false; result = null;
        hud.cover(info.title, '下一場開始了', null, '繼續', begin);
      }
    }
    global.addEventListener('resize', resize);
    document.addEventListener('visibilitychange', function () { if (document.hidden && begun && !ended && !remote) pause(); lastT = performance.now(); });
    try { var hq = /[?&]hero=(\d)/.exec(global.location.search || ''); if (hq && heroes.length) setHero(+hq[1] - 1); } catch (e) {}
    try { if (/[?&]bot=1\b/.test(global.location.search || '')) { api.setBot(true); begun = true; hud.uncover(); if (netApi) netApi.start(); } } catch (e) {}
    // 飛越測試：?fly=每秒幾公尺[&flyYaw=度][&flyAbove=離地幾公尺]。鏡頭直線飛過世界，量串流跟不跟得上（結果在 __mooso.stats 的 flyDist／flyHoles／flyMaxPending）
    try {
      var fm = /[?&]fly=([0-9.]+)/.exec(global.location.search || '');
      if (fm && +fm[1] > 0) {
        var fy = /[?&]flyYaw=(-?[0-9.]+)/.exec(global.location.search), fa = /[?&]flyAbove=([0-9.]+)/.exec(global.location.search);
        if (fy) X.mooso_set(5, +fy[1]);
        if (fa) X.mooso_set(6, +fa[1]);
        X.mooso_set(4, +fm[1]); api.fly = +fm[1]; api.bot = true; begun = true; hud.uncover();
      }
    } catch (e) {}
    api.net = netApi;
    requestAnimationFrame(frame);
    global.__mooso = api;
    try {
      if (/[?&]report=1\b/.test(global.location.search || '') && global.parent && global.parent !== global) {
        // 在沙盒框架裡外面讀不到這一頁：每半秒把狀態丟給外框（本機的 Nomen 外框模擬器用它來測試）
        setInterval(function () {
          var msg = { mooso: 'status', frames: api.frames, fps: api.fps, tier: api.tier, scale: api.scale, renderer: api.renderer, error: api.error || null, glError: gl.getError(),
            width: canvas.width, height: canvas.height, hud: api.hud ? Array.prototype.slice.call(api.hud) : null, stats: api.stats ? Array.prototype.slice.call(api.stats) : null,
            net: api.net ? api.net.stats : null, title: info.title, result: api.result, note: resultNote, covered: hud.covered() };
          global.parent.postMessage(msg, '*');
        }, 500);
      }
    } catch (e) {}
    return api;
  }

  // ------------------------------------------------------------------ 連線：WebSocket（mooso-server）
  // 伺服器每一步送一份快照（位元組）；這邊照同樣的步調送輸入（10 個位元組）。
  function makeWsNet(net, X, withBytes, log, info, notify) {
    var ws = null, acc = 0, open = false, step = 1 / (info.tickRate || 30), retry = 1000, full = false;
    var stats = { snapshots: 0, bytes: 0, players: 0, connects: 0 };
    function connect() {
      var url = net.url;
      if (/^\//.test(url)) url = (location.protocol === 'https:' ? 'wss://' : 'ws://') + location.host + url;
      try { ws = new WebSocket(url); } catch (e) { log('error', '連不上伺服器：' + e); return; }
      ws.binaryType = 'arraybuffer';
      ws.onopen = function () {
        open = true; retry = 1000; stats.connects++;
        var name = net.name;
        try { name = name || new URLSearchParams(location.search).get('name'); } catch (e) {}
        if (name) ws.send(JSON.stringify({ name: String(name).slice(0, 32) }));
        log('log', '已連上伺服器');
      };
      ws.onclose = function () {
        var was = open; open = false;
        if (full) return;
        if (was) { log('log', '和伺服器的連線中斷'); notify('連線中斷，重新連線中…'); }
        setTimeout(connect, retry); retry = Math.min(retry * 2, 10000);      // 斷了就一直試，間隔慢慢拉長
      };
      ws.onmessage = function (e) {
        if (typeof e.data === 'string') {
          var m = null;
          try { m = JSON.parse(e.data); } catch (err) { return; }
          if (!m) return;
          if (m.type === 'players' && typeof m.n === 'number') { if (stats.players && m.n !== stats.players) notify('現在 ' + (m.n | 0) + ' 個人在場上'); stats.players = m.n | 0; }
          else if (m.type === 'full') { full = true; notify('房間滿了，請晚一點再來'); }
          if (net.onText) net.onText(m);
          return;
        }
        var b = new Uint8Array(e.data);
        stats.snapshots++; stats.bytes += b.length;
        withBytes(b, function (p, n) { X.mooso_snapshot(p, n); });
      };
    }
    return {
      stats: stats,
      start: function () { if (!ws) connect(); },
      tick: function (dt) {
        if (!open) return;
        acc += dt;
        if (acc < step) return;
        acc = Math.min(acc - step, step);
        var p = X.mooso_net_input();
        ws.send(new Uint8Array(X.memory.buffer, p, 10).slice());
      }
    };
  }

  // ------------------------------------------------------------------ 匯出的頁面用這個：一份設定就開始
  // cfg：{ pack, wasm, world, net, scores }　scores：'http'（mooso serve 的 /api/score）或 'nomen'（Nomen Land 房間的 server.js）
  function fmtBoard(top) {
    if (!Array.isArray(top) || !top.length) return '';
    var lines = ['排行榜'];
    for (var i = 0; i < top.length && i < 8; i++) {
      var r = top[i] || {};
      lines.push((i + 1) + '. ' + String(r.name == null ? '無名' : r.name).slice(0, 20) + '　擊破 ' + (r.kills | 0) + '　' + (r.time | 0) + ' 秒' + (r.won ? '　勝' : ''));
    }
    return lines.join('\n');
  }
  function boot(cfg) {
    cfg = cfg || {};
    var api = null, send = null, board = '';
    var opts = {
      mount: cfg.mount || document.getElementById('game') || document.body, pack: cfg.pack || 'game.json', wasm: cfg.wasm, world: cfg.world || null,
      net: cfg.net || null, quality: cfg.quality, touch: cfg.touch, debug: cfg.debug, preserveDrawingBuffer: cfg.preserveDrawingBuffer,
      onEnd: function (r) { if (send) send(r); },
      reload: function () { if (siteReload) siteReload(); else global.location.reload(); }
    };
    var siteReload = null;
    function setBoard(top) { board = fmtBoard(top); if (api) api.setResultNote(board); }
    if (cfg.scores === 'http') {
      var base = cfg.scoresUrl || '';
      var load = function () { fetch(base + '/api/scores').then(function (r) { return r.json(); }).then(setBoard).catch(function () {}); };
      send = function (r) {
        if (cfg.net) { setTimeout(load, 600); return; }          // 多人：伺服器自己記分
        var name = '玩家';
        try { name = new URLSearchParams(location.search).get('name') || name; } catch (e) {}
        fetch(base + '/api/score', { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify({ name: name, kills: r.kills, time: r.time, won: r.won }) })
          .then(load).catch(function () {});
      };
      load();
    } else if (cfg.scores === 'nomen') {
      // Nomen Land：頁面不能連網，成績經房間送給 server.js。不在房間裡（單獨打開）就當成一個人玩。
      var room = null;
      var enter = function () {
        return room.ready().then(function () {
          send = function (r) { try { room.send({ t: 'score', kills: r.kills, time: r.time, won: r.won }); } catch (e) {} };
        }, function (err) { if (err && err.code === 'TIMEOUT') return enter(); });
      };
      try {
        import('nomen/room').then(function (m) {
          room = m.room;
          room.on('message', function (msg) { if (msg && msg.from === null && msg.data && msg.data.t === 'scores') setBoard(msg.data.top); });
          return enter();
        }).catch(function () {});
        // 房間裡的頁面不能自己 location.reload()（會被請出房間）：請站方重新載入
        import('nomen/site').then(function (m) { if (m.site && typeof m.site.reload === 'function') siteReload = function () { m.site.reload(); }; }).catch(function () {});
      } catch (e) {}
    }
    return start(opts).then(function (a) { api = a; if (board) a.setResultNote(board); return a; }, function (e) { global.__moosoError = String(e && e.message || e); throw e; });
  }

  global.Mooso = { start: start, boot: boot, BTN: BTN, HUD: HUD, STAT: STAT, version: VERSION, b64ToBytes: b64ToBytes };
})(typeof window !== 'undefined' ? window : globalThis);
