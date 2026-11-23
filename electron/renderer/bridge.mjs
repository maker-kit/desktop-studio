// Error custom properties do not survive contextBridge's Error serialization.
// Transfer plain envelopes and rebuild the domain error in the renderer realm.
export async function nativeRequest(method, params = {}) {
  const response = await window.cavo.request(method, params);
  if (!response.ok) throw Object.assign(new Error(response.error.message), { code: response.error.code, details: response.error.details });
  return response.value;
}
