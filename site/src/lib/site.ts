export const PROD_HOSTNAME = "aorta.spiritledsoftware.com";
export const PROD_URL = `https://${PROD_HOSTNAME}`;
export const REPO_URL = "https://github.com/spiritledsoftware/aorta";
export const BLOOD_URL = "https://blood-lang.org";
export const SPIRITLED_URL = "https://spiritledsoftware.com";

export function isProdSite(site: URL | undefined): boolean {
  return site?.hostname === PROD_HOSTNAME;
}
