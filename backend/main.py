# Import
import requests
from fastapi import FastAPI, Query, Depends, HTTPException, Response
from pydantic import BaseModel
from database import Base, engine, SessionLocal
from models import ScanRecord, Device, ScanDevice, KnownDevice, Alert
from sqlalchemy import select, func
from datetime import datetime
from auth import require_alerts_read, require_scans_write
from fastapi.security import HTTPBasic, HTTPBasicCredentials



app = FastAPI()


class DiscoveredDevice(BaseModel):
    ip : str
    mac : str

class Scan(BaseModel):
    devices: list[DiscoveredDevice]

class DeviceResponse(BaseModel):
    id: int
    mac_address: str
    approved : bool

class AlertResponse(BaseModel):
    id: int
    device_id: int
    scan_id: int
    alert_type: str
    created_at: datetime
    resolved_at: datetime | None

class DeviceAlertStats(BaseModel):
    device_id: int
    mac_address: str
    alert_count: int


Base.metadata.create_all(bind=engine)


@app.post("/scan" , dependencies=[Depends(require_scans_write)])
def receive_scan(scan : Scan):
    # Record the number of devices received from the ESP32 discovery scan
    count = len(scan.devices)

    with SessionLocal() as db:
        # Handle exceptions
        try:
            # Stage an entry of a scan to the SQLite database
            new_scan = ScanRecord(device_count=count)
            db.add(new_scan)
            db.flush()
            scan_id = new_scan.id

            # Iterate through the devices in the JSON
            for discovered in scan.devices:
                
                # Parse the MAC address of each device
                mac = discovered.mac.strip().upper()

                # Determine if the device is already in the database
                device = db.scalar(
                    select(Device).where(
                        Device.mac_address == mac
                    )
                )

                # If there is a device with the MAC address existing skip adding a new device
                if device is None:
                    device = Device(mac_address=mac)
                    db.add(device)
                    db.flush()

                    print(f"New device: {mac}")
                else:
                    print(f"Existing device: {mac}")
                
                # Check whether this device is approved
                approval = db.scalar(
                    select(KnownDevice).where(
                    KnownDevice.device_id == device.id
                )
                )

                if approval is None:
                    print(f"UNAPPROVED DEVICE: {mac}")
                    
                    new_alert = Alert(
                        device_id=device.id,
                        scan_id=scan_id,
                        alert_type="UNAPPROVED_DEVICE"
                        )

                    db.add(new_alert)

                    print(f"New alert registered: {mac}")

                else:
                    print(f"APPROVED DEVICE: {approval.device_name}")
                
                # Add all observations of devices to scan_devices
                observation = ScanDevice(
                    scan_id=scan_id,
                    device_id=device.id,
                    ip_address=discovered.ip
                )

                db.add(observation)
            
            # Commit the changes staged by db.add()
            db.commit()
            

        except Exception:
            db.rollback()
            raise

    # Return a JSON with the scan ID and number of devices received
    return {
        "message": "Scan received successfully",
        "scan_id": scan_id,
        "device_count": len(scan.devices)
    }



@app.get("/devices" , response_model = list[DeviceResponse])
def get_devices():
    
    with SessionLocal() as db:

        # Retrieve devices and matching approval records
        statement = (
            select(Device, KnownDevice)
            .outerjoin(
                KnownDevice,
                Device.id == KnownDevice.device_id
            )
            .order_by(Device.id)
        )

        # Execute the query
        results = db.execute(statement).all()

        # Construct the response
        return [
            DeviceResponse(
                id=device.id,
                mac_address=device.mac_address,
                approved=approval is not None
            )
            for device, approval in results
        ]
    


@app.get("/alerts", response_model=list[AlertResponse])
def get_alerts(limit: int = Query(default=100, ge=1, le=500)):

    with SessionLocal() as db:

        statement = (
            select(Alert)
            .order_by(Alert.id.desc())
            .limit(limit)
        )

        alerts = db.scalars(statement).all()

        return [
            AlertResponse(
                id=alert.id,
                device_id=alert.device_id,
                scan_id=alert.scan_id,
                alert_type=alert.alert_type,
                created_at=alert.created_at,
                resolved_at=alert.resolved_at
            )
            for alert in alerts
        ]
    

@app.get("/analytics/alerts-per-device", response_model=list[DeviceAlertStats], dependencies=[Depends(require_alerts_read)])
def get_alert_statistics():

    with SessionLocal() as db:

        statement = (
            select(
                Device.id,
                Device.mac_address,
                func.count(Alert.id).label("alert_count")
            )
            .join(
                Alert,
                Device.id == Alert.device_id
            )
            .where(
                Alert.alert_type == "UNAPPROVED_DEVICE",
                Alert.resolved_at.is_(None)
            )
            .group_by(
                Device.id,
                Device.mac_address
            )
            .order_by(
                func.count(Alert.id).desc()
            )
        )

        results = db.execute(statement).all()

        return [
            DeviceAlertStats(
                device_id=device_id,
                mac_address=mac,
                alert_count=count
            )
            for device_id, mac, count in results
        ]





basic_security = HTTPBasic()

CLIENT_SCOPES = {
    "rogue-detector-ai": "alerts:read",
    "rogue-detector-esp32": "scans:write"
}

@app.post("/auth/token")
def get_token(
    response: Response,
    credentials: HTTPBasicCredentials = Depends(basic_security)
):

    requested_scope = CLIENT_SCOPES.get(credentials.username)
    # Only allow our registered AI client.
    if requested_scope is None:
        raise HTTPException(
            status_code=401,
            detail="Invalid client"
        )

    # Ask Keycloak to issue the token.
    try:
        keycloak_response = requests.post(
            "http://127.0.0.1:8080/realms/rogue-detector/protocol/openid-connect/token",
            auth=(credentials.username, credentials.password),
            data={
                "grant_type": "client_credentials",
                "scope": requested_scope
            },
            timeout=10
        )
    except requests.RequestException:
        raise HTTPException(
            status_code=502,
            detail="Keycloak is unavailable"
        )

    if keycloak_response.status_code in (400, 401):
        raise HTTPException(
            status_code=401,
            detail="Client credentials or token request rejected"
        )

    if not keycloak_response.ok:
        raise HTTPException(
            status_code=502,
            detail="Keycloak token request failed"
        )

    token_data = keycloak_response.json()

    response.headers["Cache-Control"] = "no-store"

    return {
        "access_token": token_data["access_token"],
        "token_type": token_data["token_type"],
        "expires_in": token_data["expires_in"]
    }



