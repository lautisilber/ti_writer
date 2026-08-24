import TiWriterModule from "./ti_writer.js";

const form = document.getElementById("convert-form");
const textInput = document.getElementById("text-input");
const fileInput = document.getElementById("file-input");
const fileName = document.getElementById("file-name");
const varnameInput = document.getElementById("varname");
const folderInput = document.getElementById("folder");
const commentInput = document.getElementById("comment");
const storeTypeSelect = document.getElementById("store-type");
const latexCheckbox = document.getElementById("latex");
const convertBtn = document.getElementById("convert-btn");
const status = document.getElementById("status");

function setStatus(message, kind) {
  status.textContent = message;
  status.className = "status" + (kind ? " " + kind : "");
}

fileInput.addEventListener("change", async () => {
  const file = fileInput.files[0];
  if (!file) {
    fileName.textContent = "";
    return;
  }
  fileName.textContent = file.name;
  textInput.value = await file.text();
  if (!varnameInput.value) {
    const base = file.name.replace(/\.[^.]*$/, "");
    varnameInput.value = base.toUpperCase().replace(/[^A-Z0-9]/g, "").slice(0, 8);
  }
});

setStatus("Loading converter…");
convertBtn.disabled = true;

const Module = await TiWriterModule();
const build = Module.cwrap("wasm_build_ti_file", "number", [
  "number", "number", "number", "string", "string", "string", "number", "number", "number",
]);
const lastError = Module.cwrap("wasm_last_error", "string", []);
const storeTypeOf = {
  ram: Module.ccall("wasm_store_ram", "number", [], []),
  locked: Module.ccall("wasm_store_locked", "number", [], []),
  archive: Module.ccall("wasm_store_archive", "number", [], []),
};

convertBtn.disabled = false;
setStatus("");

function buildTiFile(text, varName, folder, comment, storeType, latex) {
  const inputBytes = new TextEncoder().encode(text);
  const inputPtr = Module._malloc(inputBytes.length || 1);
  Module.HEAPU8.set(inputBytes, inputPtr);

  const outLenPtr = Module._malloc(4);
  const resultPtr = build(
    inputPtr, inputBytes.length, 0, varName, folder, comment, storeType, latex ? 1 : 0, outLenPtr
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
      latexCheckbox.checked
    );
    downloadBytes(bytes, `${varName}.89t`);
    setStatus(`Downloaded ${varName}.89t (${bytes.length} bytes).`, "success");
  } catch (err) {
    setStatus(err.message, "error");
  } finally {
    convertBtn.disabled = false;
  }
});
