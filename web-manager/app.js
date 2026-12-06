const $ = (id) => document.getElementById(id);
const base = () => $("api").value.trim().replace(/\/$/, "");
const authHeaders = () => ({ Authorization: `Bearer ${$("token").value.trim()}` });
const imageUrls = [];

function clearImageUrls() {
  while (imageUrls.length) URL.revokeObjectURL(imageUrls.pop());
}

async function api(path, options = {}) {
  if (!base() || !$("token").value.trim()) throw new Error("Enter the Worker URL and access token first.");
  const response = await fetch(`${base()}${path}`, {
    ...options,
    headers: { ...authHeaders(), ...(options.headers || {}) }
  });
  if (!response.ok) {
    let message = `HTTP ${response.status}`;
    try { message = (await response.json()).error || message; } catch {}
    throw new Error(message);
  }
  return response;
}

$("upload").addEventListener("click", async () => {
  const files = [...$("files").files];
  if (!files.length) { $("status").textContent = "Choose one or more files first."; return; }
  $("upload").disabled = true;
  try {
    for (const file of files) {
      $("status").textContent = `Uploading ${file.name}…`;
      await api(`/api/files?name=${encodeURIComponent(file.name)}`, {
        method: "POST",
        headers: { "Content-Type": file.type || "application/octet-stream" },
        body: file
      });
    }
    $("status").textContent = "Upload complete.";
    $("files").value = "";
    await Promise.all([refreshGallery(), refreshFiles()]);
  } catch (error) {
    $("status").textContent = error.message;
  } finally { $("upload").disabled = false; }
});

async function loadImage(key) {
  const response = await api(`/api/files/${encodeURIComponent(key)}`);
  const blob = await response.blob();
  const objectUrl = URL.createObjectURL(blob);
  imageUrls.push(objectUrl);
  return objectUrl;
}

async function refreshGallery() {
  const gallery = $("gallery");
  gallery.replaceChildren();
  clearImageUrls();
  try {
    const [galleryResponse, wallpaperResponse] = await Promise.all([
      api("/api/gallery"), api("/api/wallpaper")
    ]);
    const data = await galleryResponse.json();
    const wallpaper = await wallpaperResponse.json();
    if (wallpaper.key) {
      const preview = document.createElement("img");
      preview.alt = "Current wallpaper";
      preview.src = await loadImage(wallpaper.key);
      $("wallpaper").replaceChildren(preview);
    } else {
      $("wallpaper").textContent = "No wallpaper selected";
    }
    if (!data.images.length) {
      gallery.textContent = "No images found. Upload JPG, PNG or WebP files to get started.";
      return;
    }
    for (const file of data.images) {
      const card = document.createElement("article");
      card.className = "image-card";
      const image = document.createElement("img");
      image.alt = file.originalName;
      image.loading = "lazy";
      image.src = await loadImage(file.key);
      const name = document.createElement("p");
      name.textContent = file.originalName;
      const select = document.createElement("button");
      select.textContent = file.key === wallpaper.key ? "Current wallpaper" : "Set as wallpaper";
      select.disabled = file.key === wallpaper.key;
      select.addEventListener("click", async () => {
        select.disabled = true;
        try {
          await api("/api/wallpaper", {
            method: "PUT",
            headers: { "Content-Type": "application/json" },
            body: JSON.stringify({ key: file.key })
          });
          $("status").textContent = "Wallpaper saved to Cloud.";
          await refreshGallery();
        } catch (error) {
          $("status").textContent = error.message;
          select.disabled = false;
        }
      });
      card.append(image, name, select);
      gallery.append(card);
    }
  } catch (error) {
    gallery.textContent = error.message;
  }
}

async function refreshFiles() {
  const list = $("list");
  list.replaceChildren();
  try {
    const response = await api("/api/files");
    const data = await response.json();
    for (const file of data.files) {
      const li = document.createElement("li");
      const kind = file.contentType.startsWith("audio/") || file.originalName.toLowerCase().endsWith(".mp3") ? "MUSIC" : (file.contentType.startsWith("video/") || /\\.(mjpeg|mjpg|avi)$/i.test(file.originalName) ? "VIDEO" : (file.contentType.startsWith("image/") ? "IMAGE" : "FILE"));\n      li.textContent = `${kind} · ${file.originalName} · ${(file.size / 1024).toFixed(1)} KB · ${file.contentType}`;
      list.append(li);
    }
    if (!data.files.length) list.textContent = "No files uploaded yet.";
  } catch (error) { $("status").textContent = error.message; }
}

$("refreshGallery").addEventListener("click", refreshGallery);
$("refresh").addEventListener("click", refreshFiles);
