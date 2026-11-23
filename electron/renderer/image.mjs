export async function inspectImage(base64) {
  const bytes = Uint8Array.from(atob(base64), character => character.charCodeAt(0));
  const bitmap = await createImageBitmap(new Blob([bytes], { type: 'image/jpeg' }));
  try { return { width: bitmap.width, height: bitmap.height }; } finally { bitmap.close(); }
}
