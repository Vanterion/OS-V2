const $ = (id) => document.getElementById(id);
const headers = () => ({ Authorization: `Bearer ${$("token").value.trim()}` });
const base = () => $("api").value.trim().replace(/\/$/, "");
$("upload").addEventListener("click", async () => {
  const files = [...$("files").files];
  if (!base() || !headers().Authorization || !files.length) {
    $("status").textContent = "Enter the Worker URL, access token, and select files.";
    return;
  }
  $("upload").disabled = true;
  try {
    for (const file of files) {
      $("status").textContent = `Uploading ${file.name}…`;
      const response = await fetch(`${base()}/api/files?name=${encodeURIComponent(file.name)}`, {
        method: "POST", headers: { ...headers(), "Content-Type": file.type || "application/octet-stream" }, body: file
      });
      if (!response.ok) throw new Error(`${file.name}: HTTP ${response.status}`);
    }
    $("status").textContent = "Upload complete.";
    await refresh();
  } catch (error) {
    $("status").textContent = error.message;
  } finally { $("upload").disabled = false; }
});
async function refresh() {
  $("list").replaceChildren();
  if (!base() || !headers().Authorization) return;
  const response = await fetch(`${base()}/api/files`, { headers: headers() });
  if (!response.ok) { $("status").textContent = `List failed: HTTP ${response.status}`; return; }
  const data = await response.json();
  for (const file of data.files) {
    const li = document.createElement("li");
    li.textContent = `${file.key} · ${(file.size / 1024).toFixed(1)} KB`;
    $("list").append(li);
  }
}
$("refresh").addEventListener("click", refresh);
