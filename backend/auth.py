import jwt

from jwt import PyJWKClient
from fastapi import Depends, HTTPException
from fastapi.security import (
    HTTPBearer,
    HTTPAuthorizationCredentials
)

ISSUER = "http://127.0.0.1:8080/realms/rogue-detector"
AUDIENCE = "rogue-detector-api"
CLIENT_ID = "rogue-detector-ai"

bearer_scheme = HTTPBearer(auto_error=False)

jwks_client = PyJWKClient(
    f"{ISSUER}/protocol/openid-connect/certs",
    timeout=5
)


def require_alerts_read(
    credentials: HTTPAuthorizationCredentials | None =
        Depends(bearer_scheme)
):

    if credentials is None:
        raise HTTPException(
            status_code=401,
            detail="Missing access token"
        )

    token = credentials.credentials

    try:
        signing_key = jwks_client.get_signing_key_from_jwt(token)

        payload = jwt.decode(
            token,
            signing_key.key,
            algorithms=["RS256"],
            issuer=ISSUER,
            audience=AUDIENCE,
            options={"require": ["exp", "iss", "aud"]}
        )

    except jwt.PyJWTError:
        raise HTTPException(
            status_code=401,
            detail="Invalid or expired access token"
        )

    except jwt.PyJWKClientError:
        raise HTTPException(
            status_code=401,
            detail="Unable to validate access token"
        )

    if payload.get("azp") != CLIENT_ID:
        raise HTTPException(
            status_code=403,
            detail="Unauthorized client"
        )

    scopes = payload.get("scope", "").split()

    if "alerts:read" not in scopes:
        raise HTTPException(
            status_code=403,
            detail="Insufficient permissions"
        )

    return payload