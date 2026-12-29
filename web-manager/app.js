const $ = id => document.getElementById(id);
const base = () => $("api").value.trim().replace(/\/+$/, "");
const authHeaders = () => ({ Authorization: "Bearer " + $("token").value.trim() });
const imageUrls = [];
let galleryRequest = 0;
let filesRequest = 0;

function clearImageUrls() {
  while (imageUrls.length) URL.revokeObjectURL(imageUrls.pop());
}

async function api(path, options = {}, timeoutMs = 15000) {
  if (!base() || !$("token").value.trim()) throw new Error("Enter the Worker URL and access token first.");
  const controller = new AbortController();
  const timeoutId = window.setTimeout(() => controller.abort(), timeoutMs);
  try {
    const response = await fetch(base() + path, {
      ...options,
      signal: controller.signal,
      headers: { ...authHeaders(), ...(options.headers || {}) }
    });
    if (!response.ok) {
      let message = "HTTP " + response.status;
      try {
        const data = await response.json();
        message = data.error || message;
      } catch {}
      if (response.status === 401 || response.status === 403) message = "Access denied. Check the Worker URL and token.";
      throw new Error(message);
    }
    return response;
  } catch (error) {
    if (error.name === "AbortError") throw new Error("The request timed out. Try again.");
    throw error;
  } finally {
    window.clearTimeout(timeoutId);
  }
}

async function loadImage(key, targetUrls) {
  const response = await api("/api/files/" + encodeURIComponent(key));
  const blob = await response.blob();
  const objectUrl = URL.createObjectURL(blob);
  targetUrls.push(objectUrl);
  return objectUrl;
}

async function refreshGallery() {
  const requestId = ++galleryRequest;
  const nextUrls = [];
  const gallery = $("gallery");
  $("status").textContent = "Loading gallery…";
  try {
    const [galleryResponse, wallpaperResponse] = await Promise.all([
      api("/api/gallery"),
      api("/api/wallpaper")
    ]);
    const data = await galleryResponse.json();
    const wallpaper = await wallpaperResponse.json();
    if (!Array.isArray(data.images)) throw new Error("The gallery response is invalid.");

    let wallpaperPreview = document.createTextNode("No wallpaper selected");
    if (wallpaper.key) {
      const preview = document.createElement("img");
      preview.alt = "Current wallpaper";
      preview.src = await loadImage(wallpaper.key, nextUrls);
      wallpaperPreview = preview;
    }

    const fragment = document.createDocumentFragment();
    if (!data.images.length) {
      fragment.append(document.createTextNode("No images found. Upload JPG, PNG or WebP files to get started."));
    } else {
      for (const file of data.images) {
        const card = document.createElement("article");
        card.className = "image-card";
        const image = document.createElement("img");
        image.alt = String(file.originalName || "Uploaded image");
        image.loading = "lazy";
        image.src = await loadImage(file.key, nextUrls);

        const name = document.createElement("p");
        name.textContent = String(file.originalName || "Unnamed file");

        const select = document.createElement("button");
        select.type = "button";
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
        fragment.append(card);
      }
    }

    if (requestId !== galleryRequest) {
      nextUrls.forEach(URL.revokeObjectURL);
      return;
    }

    clearImageUrls();
    imageUrls.push(...nextUrls);
    $("wallpaper").replaceChildren(wallpaperPreview);
    gallery.replaceChildren(fragment);
    $("status").textContent = "Gallery updated.";
  } catch (error) {
    nextUrls.forEach(URL.revokeObjectURL);
    if (requestId === galleryRequest) $("status").textContent = error.message;
  }
}

async function refreshFiles() {
  const requestId = ++filesRequest;
  const list = $("list");
  $("status").textContent = "Loading files…";
  try {
    const response = await api("/api/files");
    const data = await response.json();
    if (!Array.isArray(data.files)) throw new Error("The file list response is invalid.");
    const fragment = document.createDocumentFragment();

    for (const file of data.files) {
      const li = document.createElement("li");
      const contentType = String(file.contentType || "");
      const name = String(file.originalName || "unnamed");
      const lowerName = name.toLowerCase();
      const size = Number(file.size);
      const kind = contentType.startsWith("audio/") || lowerName.endsWith(".mp3")
        ? "MUSIC"
        : contentType.startsWith("video/") || /\.(mjpeg|mjpg|avi)$/i.test(name)
          ? "VIDEO"
          : contentType.startsWith("image/")
            ? "IMAGE"
            : "FILE";
      li.textContent = kind + " · " + name + " · " + (Number.isFinite(size) ? (size / 1024).toFixed(1) : "—") + " KB · " + (contentType || "unknown type");
      fragment.append(li);
    }

    if (!data.files.length) fragment.append(document.createTextNode("No files uploaded yet."));
    if (requestId !== filesRequest) return;
    list.replaceChildren(fragment);
    $("status").textContent = "File list updated.";
  } catch (error) {
    if (requestId === filesRequest) $("status").textContent = error.message;
  }
}

$("upload").addEventListener("click", async () => {
  const files = [...$("files").files];
  if (!files.length) {
    $("status").textContent = "Choose one or more files first.";
    return;
  }

  $("upload").disabled = true;
  try {
    for (const file of files) {
      $("status").textContent = "Uploading " + file.name + "…";
      await api("/api/files?name=" + encodeURIComponent(file.name), {
        method: "POST",
        headers: { "Content-Type": file.type || "application/octet-stream" },
        body: file
      }, 120000);
    }
    $("status").textContent = "Upload complete.";
    $("files").value = "";
    await Promise.all([refreshGallery(), refreshFiles()]);
  } catch (error) {
    $("status").textContent = error.message;
  } finally {
    $("upload").disabled = false;
  }
});

$("refreshGallery").addEventListener("click", refreshGallery);
$("refresh").addEventListener("click", refreshFiles);
window.addEventListener("pagehide", clearImageUrls, { once: true });
