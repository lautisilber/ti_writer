import TiWriterModule from "./ti_writer.js";

const form = document.getElementById("convert-form");
const dropzone = document.getElementById("dropzone");
const textInput = document.getElementById("text-input");
const fileInput = document.getElementById("file-input");
const fileName = document.getElementById("file-name");
const varnameInput = document.getElementById("varname");
const folderInput = document.getElementById("folder");
const commentInput = document.getElementById("comment");
const storeTypeSelect = document.getElementById("store-type");
const latexCheckbox = document.getElementById("latex");
const asciiFoldCheckbox = document.getElementById("ascii-fold");
const asciiFoldAlwaysCheckbox = document.getElementById("ascii-fold-always");
const convertBtn = document.getElementById("convert-btn");
const status = document.getElementById("status");

function setStatus(message, kind) {
  status.textContent = message;
  status.className = "status" + (kind ? " " + kind : "");
}

async function loadFile(file) {
  if (!file) return;
  fileName.textContent = file.name;
  textInput.value = await file.text();
  if (!varnameInput.value) {
    const base = file.name.replace(/\.[^.]*$/, "");
    varnameInput.value = base.toUpperCase().replace(/[^A-Z0-9]/g, "").slice(0, 8);
  }
}

fileInput.addEventListener("change", () => loadFile(fileInput.files[0]));

// "Always fold" only does anything when folding itself is enabled -- grey
// it out otherwise so it's clear it's a no-op rather than silently ignored.
function syncAsciiFoldAlwaysState() {
  asciiFoldAlwaysCheckbox.disabled = !asciiFoldCheckbox.checked;
}
asciiFoldCheckbox.addEventListener("change", syncAsciiFoldAlwaysState);
syncAsciiFoldAlwaysState();

// Drag-and-drop onto the whole text field. A counter (rather than a plain
// enter/leave toggle) avoids flicker from dragenter/dragleave firing on
// child elements (the textarea, the file row) as the pointer moves over them.
let dragCounter = 0;

dropzone.addEventListener("dragenter", (event) => {
  event.preventDefault();
  dragCounter++;
  dropzone.classList.add("dragover");
});

dropzone.addEventListener("dragover", (event) => {
  event.preventDefault(); // required to allow a drop
});

dropzone.addEventListener("dragleave", () => {
  dragCounter = Math.max(0, dragCounter - 1);
  if (dragCounter === 0) dropzone.classList.remove("dragover");
});

dropzone.addEventListener("drop", (event) => {
  event.preventDefault();
  dragCounter = 0;
  dropzone.classList.remove("dragover");
  const file = event.dataTransfer.files[0];
  if (file) loadFile(file);
});

setStatus("Loading converter…");
convertBtn.disabled = true;

const Module = await TiWriterModule();
const build = Module.cwrap("wasm_build_ti_file", "number", [
  "number", "number", "number", "string", "string", "string", "number", "number", "number",
  "number", "number",
]);
const lastError = Module.cwrap("wasm_last_error", "string", []);
const storeTypeOf = {
  ram: Module.ccall("wasm_store_ram", "number", [], []),
  locked: Module.ccall("wasm_store_locked", "number", [], []),
  archive: Module.ccall("wasm_store_archive", "number", [], []),
};

convertBtn.disabled = false;
setStatus("");

function buildTiFile(text, varName, folder, comment, storeType, latex, asciiFold, asciiFoldAlways) {
  const inputBytes = new TextEncoder().encode(text);
  const inputPtr = Module._malloc(inputBytes.length || 1);
  Module.HEAPU8.set(inputBytes, inputPtr);

  const outLenPtr = Module._malloc(4);
  const resultPtr = build(
    inputPtr, inputBytes.length, 0, varName, folder, comment, storeType,
    latex ? 1 : 0, asciiFold ? 1 : 0, asciiFoldAlways ? 1 : 0, outLenPtr
  );
  Module._free(inputPtr);

  if (resultPtr === 0) {
    const message = lastError();
    Module._free(outLenPtr);
    throw new Error(message);
  }

  const outLen = Module.HEAPU32[outLenPtr / 4];
  Module._free(outLenPtr);
  const bytes = Module.HEAPU8.slice(resultPtr, resultPtr + outLen);
  Module._free(resultPtr);
  return bytes;
}

function setSuccessStatus(varName, byteLength) {
  status.textContent = "";
  status.className = "status success";
  // Built with DOM nodes rather than innerHTML so this stays safe
  // regardless of what's in varName (user input), even though it's
  // capped at 8 chars in the UI.
  status.append(`Downloaded ${varName}.89t (${byteLength} bytes). Upload it to your calculator with `);
  const link = document.createElement("a");
  link.href = "https://tiplanet.org/scripts/webtilibs/webtilp.html";
  link.textContent = "webtilp";
  link.target = "_blank";
  link.rel = "noopener noreferrer";
  status.append(link, ".");
}

function downloadBytes(bytes, filename) {
  const blob = new Blob([bytes], { type: "application/octet-stream" });
  const url = URL.createObjectURL(blob);
  const a = document.createElement("a");
  a.href = url;
  a.download = filename;
  document.body.appendChild(a);
  a.click();
  a.remove();
  URL.revokeObjectURL(url);
}

form.addEventListener("submit", (event) => {
  event.preventDefault();

  const varName = varnameInput.value.trim();
  if (!varName) {
    setStatus("Variable name is required.", "error");
    return;
  }

  convertBtn.disabled = true;
  try {
    const bytes = buildTiFile(
      textInput.value,
      varName,
      folderInput.value.trim(),
      commentInput.value.trim(),
      storeTypeOf[storeTypeSelect.value],
      latexCheckbox.checked,
      asciiFoldCheckbox.checked,
      asciiFoldAlwaysCheckbox.checked
    );
    downloadBytes(bytes, `${varName}.89t`);
    setSuccessStatus(varName, bytes.length);
  } catch (err) {
    setStatus(err.message, "error");
  } finally {
    convertBtn.disabled = false;
  }
});
