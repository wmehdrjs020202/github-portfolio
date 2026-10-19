import json
import os
import secrets
from datetime import datetime
from pathlib import Path

from dotenv import load_dotenv
from flask import Flask, jsonify, redirect, render_template, request, send_from_directory, session, url_for
from werkzeug.utils import secure_filename
import mysql.connector


BASE_DIR = Path(__file__).resolve().parent
STATIC_DIR = BASE_DIR / "static"
load_dotenv(BASE_DIR / ".env")

app = Flask(__name__)
app.json.ensure_ascii = False
app.secret_key = os.getenv("FLASK_SECRET_KEY") or secrets.token_hex(32)

RUNTIME_MYSQL_PASSWORD: str | None = None

DEFAULT_BOARD_NAME = "Arduino 4채널 relay shiled"
LEGACY_BOARD_NAMES = {"Arduino Mega PCB", "", None}
DEFAULT_COMPONENT_ROIS = [
    {"component_code": "ROI_1", "component_name": "스위치", "roi_x": 14, "roi_y": 25, "roi_w": 87, "roi_h": 41},
    {"component_code": "ROI_2", "component_name": "터미널 블록 1", "roi_x": 29, "roi_y": 147, "roi_w": 57, "roi_h": 156},
    {"component_code": "ROI_3", "component_name": "릴레이 1", "roi_x": 111, "roi_y": 174, "roi_w": 204, "roi_h": 60},
    {"component_code": "ROI_4", "component_name": "릴레이 2", "roi_x": 349, "roi_y": 243, "roi_w": 207, "roi_h": 63},
    {"component_code": "ROI_5", "component_name": "터미널 블록2", "roi_x": 576, "roi_y": 146, "roi_w": 51, "roi_h": 154},
    {"component_code": "ROI_6", "component_name": "다이오드", "roi_x": 515, "roi_y": 66, "roi_w": 47, "roi_h": 19},
    {"component_code": "ROI_7", "component_name": "기울기 검사", "roi_x": 115, "roi_y": 245, "roi_w": 202, "roi_h": 62},
    {"component_code": "ROI_8", "component_name": "핀1", "roi_x": 258, "roi_y": 86, "roi_w": 38, "roi_h": 44},
    {"component_code": "ROI_9", "component_name": "릴레이 3", "roi_x": 352, "roi_y": 182, "roi_w": 203, "roi_h": 56},
    {"component_code": "ROI_10", "component_name": "다이오드 핀", "roi_x": 444, "roi_y": 70, "roi_w": 51, "roi_h": 15},
    {"component_code": "ROI_11", "component_name": "핀2", "roi_x": 195, "roi_y": 93, "roi_w": 33, "roi_h": 43},
    {"component_code": "ROI_12", "component_name": "핀3", "roi_x": 564, "roi_y": 94, "roi_w": 37, "roi_h": 30},
]


def get_upload_root() -> Path:
    """MFC가 보낸 검사 이미지를 static/uploads 아래에 저장합니다."""
    upload_folder = os.getenv("UPLOAD_FOLDER", "static/uploads").replace("\\", "/")
    if not upload_folder.startswith("static/"):
        upload_folder = f"static/{upload_folder}"

    upload_root = BASE_DIR / upload_folder
    upload_root.mkdir(parents=True, exist_ok=True)
    return upload_root


def get_current_mysql_password() -> str:
    env_password = os.getenv("MYSQL_PASSWORD", "")
    if env_password:
        return env_password
    return RUNTIME_MYSQL_PASSWORD or ""


def get_mysql_database_name() -> str:
    return os.getenv("MYSQL_DATABASE", "disparity_inspection")


def quote_mysql_identifier(identifier: str) -> str:
    return f"`{identifier.replace('`', '``')}`"


def make_db_config(password: str | None = None, include_database: bool = True) -> dict:
    config = {
        "host": os.getenv("MYSQL_HOST", "127.0.0.1"),
        "port": int(os.getenv("MYSQL_PORT", "3306")),
        "user": os.getenv("MYSQL_USER", "root"),
        "password": get_current_mysql_password() if password is None else password,
        "charset": "utf8mb4",
        "use_unicode": True,
    }
    if include_database:
        config["database"] = get_mysql_database_name()
    return config


def get_db_connection():
    """MySQL 접속 정보는 코드가 아니라 .env 파일에서 읽습니다."""
    return mysql.connector.connect(**make_db_config())


def ensure_database_exists(password: str):
    connection = mysql.connector.connect(**make_db_config(password=password, include_database=False))
    cursor = connection.cursor()
    try:
        cursor.execute(
            f"CREATE DATABASE IF NOT EXISTS {quote_mysql_identifier(get_mysql_database_name())} "
            "CHARACTER SET utf8mb4"
        )
        connection.commit()
    finally:
        cursor.close()
        connection.close()


def test_db_password(password: str):
    try:
        return mysql.connector.connect(**make_db_config(password=password))
    except mysql.connector.Error as error:
        if getattr(error, "errno", None) != 1049:
            raise
        ensure_database_exists(password)
        return mysql.connector.connect(**make_db_config(password=password))


def get_table_columns(cursor, table_name: str) -> set[str]:
    """테이블에 실제로 존재하는 컬럼 이름을 가져옵니다."""
    cursor.execute(f"SHOW COLUMNS FROM `{table_name}`")
    columns = set()
    for row in cursor.fetchall():
        if isinstance(row, dict):
            columns.add(row.get("Field") or next(iter(row.values())))
        else:
            columns.add(row[0])
    return columns


def table_exists(cursor, table_name: str) -> bool:
    cursor.execute("SHOW TABLES LIKE %s", (table_name,))
    return cursor.fetchone() is not None


def ensure_column(cursor, table_name: str, column_name: str, column_sql: str):
    if not table_exists(cursor, table_name):
        return

    if column_name not in get_table_columns(cursor, table_name):
        cursor.execute(f"ALTER TABLE `{table_name}` ADD COLUMN {column_sql}")


def seed_default_component_rois(cursor):
    default_codes = [roi["component_code"] for roi in DEFAULT_COMPONENT_ROIS]
    if default_codes:
        placeholders = ", ".join(["%s"] * len(default_codes))
        cursor.execute(
            f"""
            UPDATE component_roi_definition
            SET is_active = 0
            WHERE board_name = %s
              AND component_code LIKE 'ROI_%'
              AND component_code NOT IN ({placeholders})
            """,
            [DEFAULT_BOARD_NAME, *default_codes],
        )

    for roi in DEFAULT_COMPONENT_ROIS:
        cursor.execute(
            """
            INSERT INTO component_roi_definition (
                board_name, component_code, component_name,
                roi_x, roi_y, roi_w, roi_h, coordinate_space, is_active, note
            )
            VALUES (%s, %s, %s, %s, %s, %s, %s, 'warped_board_640x360', 1, %s)
            ON DUPLICATE KEY UPDATE
                component_name = VALUES(component_name),
                roi_x = VALUES(roi_x),
                roi_y = VALUES(roi_y),
                roi_w = VALUES(roi_w),
                roi_h = VALUES(roi_h),
                coordinate_space = VALUES(coordinate_space),
                is_active = 1,
                note = VALUES(note)
            """,
            (
                DEFAULT_BOARD_NAME,
                roi["component_code"],
                roi["component_name"],
                roi["roi_x"],
                roi["roi_y"],
                roi["roi_w"],
                roi["roi_h"],
                json.dumps({"source": "project_default", **roi}, ensure_ascii=False),
            ),
        )


def ensure_baseline_schema(cursor):
    """정상 기준/결함 검사 v1에서 사용하는 테이블을 보장합니다."""
    cursor.execute(
        """
        CREATE TABLE IF NOT EXISTS inspection_run (
            run_id BIGINT AUTO_INCREMENT PRIMARY KEY,
            board_name VARCHAR(100) NOT NULL,
            algorithm_name VARCHAR(100) NOT NULL,
            result_status VARCHAR(20) NOT NULL,
            baseline_id BIGINT NULL,
            defect_summary TEXT NULL,
            sample_label VARCHAR(20) NULL,
            sample_summary_json TEXT NULL,
            roi_decision_detail_json TEXT NULL,
            inspected_at DATETIME NOT NULL,
            note TEXT NULL,
            KEY idx_inspection_run_status (result_status),
            KEY idx_inspection_run_baseline_id (baseline_id),
            KEY idx_inspection_run_inspected_at (inspected_at)
        ) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4
        """
    )

    cursor.execute(
        """
        CREATE TABLE IF NOT EXISTS roi_height_result (
            roi_result_id BIGINT AUTO_INCREMENT PRIMARY KEY,
            run_id BIGINT NOT NULL,
            logical_roi_index INT NULL,
            part_name VARCHAR(100) NOT NULL,
            defect_status VARCHAR(50) NULL,
            avg_height_mm DOUBLE NULL,
            median_height_mm DOUBLE NULL,
            std_height_mm DOUBLE NULL,
            max_height_mm DOUBLE NULL,
            valid_percent DOUBLE NULL,
            hole_percent DOUBLE NULL,
            baseline_height_mm DOUBLE NULL,
            difference_mm DOUBLE NULL,
            baseline_valid_percent DOUBLE NULL,
            inspection_valid_percent DOUBLE NULL,
            decision_reason TEXT NULL,
            created_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
            KEY idx_roi_height_result_run_id (run_id)
        ) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4
        """
    )

    cursor.execute(
        """
        CREATE TABLE IF NOT EXISTS inspection_image (
            image_id BIGINT AUTO_INCREMENT PRIMARY KEY,
            run_id BIGINT NOT NULL,
            image_type VARCHAR(50) NOT NULL,
            file_path VARCHAR(500) NOT NULL,
            created_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
            KEY idx_inspection_image_run_id (run_id),
            KEY idx_inspection_image_type (image_type)
        ) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4
        """
    )

    cursor.execute(
        """
        CREATE TABLE IF NOT EXISTS component_roi_definition (
            roi_id BIGINT AUTO_INCREMENT PRIMARY KEY,
            board_name VARCHAR(100) NOT NULL,
            component_code VARCHAR(64) NOT NULL,
            component_name VARCHAR(100) NOT NULL,
            roi_x INT NOT NULL,
            roi_y INT NOT NULL,
            roi_w INT NOT NULL,
            roi_h INT NOT NULL,
            coordinate_space VARCHAR(64) NOT NULL DEFAULT 'warped_board_640x360',
            is_active TINYINT(1) NOT NULL DEFAULT 1,
            note TEXT NULL,
            created_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
            updated_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP ON UPDATE CURRENT_TIMESTAMP,
            UNIQUE KEY uq_component_roi_definition_board_code (board_name, component_code)
        ) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4
        """
    )

    cursor.execute(
        """
        CREATE TABLE IF NOT EXISTS normal_baseline (
            baseline_id BIGINT AUTO_INCREMENT PRIMARY KEY,
            board_name VARCHAR(100) NOT NULL,
            baseline_version INT NOT NULL,
            sample_count INT NOT NULL,
            is_active TINYINT(1) NOT NULL DEFAULT 1,
            coordinate_space VARCHAR(64) NOT NULL DEFAULT 'warped_board_640x360',
            calibration_file VARCHAR(255) NULL,
            image_width INT NULL,
            image_height INT NULL,
            board_roi_json TEXT NULL,
            roi_signature TEXT NULL,
            reference_warped_image_path VARCHAR(500) NULL,
            reference_depth_image_path VARCHAR(500) NULL,
            note TEXT NULL,
            created_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
            UNIQUE KEY uq_normal_baseline_board_version (board_name, baseline_version),
            KEY idx_normal_baseline_active (board_name, is_active, baseline_version)
        ) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4
        """
    )

    cursor.execute(
        """
        CREATE TABLE IF NOT EXISTS normal_baseline_roi (
            baseline_roi_id BIGINT AUTO_INCREMENT PRIMARY KEY,
            baseline_id BIGINT NOT NULL,
            component_code VARCHAR(64) NOT NULL,
            component_name VARCHAR(100) NOT NULL,
            roi_x INT NOT NULL,
            roi_y INT NOT NULL,
            roi_w INT NOT NULL,
            roi_h INT NOT NULL,
            mean_height_mm DOUBLE NULL,
            median_height_mm DOUBLE NULL,
            std_height_mm DOUBLE NULL,
            mad_height_mm DOUBLE NULL,
            robust_sigma_mm DOUBLE NULL,
            max_height_mm DOUBLE NULL,
            valid_percent_mean DOUBLE NULL,
            valid_percent_mad DOUBLE NULL,
            hole_percent_mean DOUBLE NULL,
            hole_percent_mad DOUBLE NULL,
            tilt_x_median_mm DOUBLE NULL,
            tilt_x_mad_mm DOUBLE NULL,
            tilt_x_robust_sigma_mm DOUBLE NULL,
            tilt_y_median_mm DOUBLE NULL,
            tilt_y_mad_mm DOUBLE NULL,
            tilt_y_robust_sigma_mm DOUBLE NULL,
            tilt_magnitude_median_mm DOUBLE NULL,
            tilt_magnitude_mad_mm DOUBLE NULL,
            tilt_magnitude_robust_sigma_mm DOUBLE NULL,
            plane_tilt_x_median_mm DOUBLE NULL,
            plane_tilt_x_mad_mm DOUBLE NULL,
            plane_tilt_x_robust_sigma_mm DOUBLE NULL,
            plane_tilt_y_median_mm DOUBLE NULL,
            plane_tilt_y_mad_mm DOUBLE NULL,
            plane_tilt_y_robust_sigma_mm DOUBLE NULL,
            plane_tilt_magnitude_median_mm DOUBLE NULL,
            plane_tilt_magnitude_mad_mm DOUBLE NULL,
            plane_tilt_magnitude_robust_sigma_mm DOUBLE NULL,
            plane_angle_median_deg DOUBLE NULL,
            plane_angle_mad_deg DOUBLE NULL,
            plane_angle_robust_sigma_deg DOUBLE NULL,
            histogram_json TEXT NULL,
            profile_json TEXT NULL,
            created_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
            KEY idx_normal_baseline_roi_baseline_id (baseline_id),
            CONSTRAINT fk_normal_baseline_roi_baseline
                FOREIGN KEY (baseline_id) REFERENCES normal_baseline (baseline_id)
                ON DELETE CASCADE
        ) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4
        """
    )

    cursor.execute(
        """
        CREATE TABLE IF NOT EXISTS defect_result (
            defect_result_id BIGINT AUTO_INCREMENT PRIMARY KEY,
            run_id BIGINT NULL,
            baseline_id BIGINT NULL,
            component_code VARCHAR(64) NOT NULL,
            component_name VARCHAR(100) NOT NULL,
            defect_type ENUM('OK', 'MISSING', 'LIFTED', 'DAMAGED', 'REVIEW', 'ERROR') NOT NULL DEFAULT 'REVIEW',
            defect_score DOUBLE NULL,
            measured_mean_height_mm DOUBLE NULL,
            measured_median_height_mm DOUBLE NULL,
            measured_std_height_mm DOUBLE NULL,
            measured_max_height_mm DOUBLE NULL,
            valid_percent DOUBLE NULL,
            hole_percent DOUBLE NULL,
            threshold_mm DOUBLE NULL,
            measurement_json TEXT NULL,
            note TEXT NULL,
            created_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
            KEY idx_defect_result_run_id (run_id),
            KEY idx_defect_result_baseline_id (baseline_id),
            KEY idx_defect_result_type (defect_type)
        ) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4
        """
    )

    ensure_column(cursor, "inspection_run", "baseline_id", "`baseline_id` BIGINT NULL")
    ensure_column(cursor, "inspection_run", "defect_summary", "`defect_summary` TEXT NULL")
    ensure_column(cursor, "inspection_run", "sample_label", "`sample_label` VARCHAR(20) NULL")
    ensure_column(cursor, "inspection_run", "sample_summary_json", "`sample_summary_json` TEXT NULL")
    ensure_column(cursor, "inspection_run", "roi_decision_detail_json", "`roi_decision_detail_json` TEXT NULL")
    ensure_column(cursor, "normal_baseline_roi", "mad_height_mm", "`mad_height_mm` DOUBLE NULL")
    ensure_column(cursor, "normal_baseline_roi", "robust_sigma_mm", "`robust_sigma_mm` DOUBLE NULL")
    ensure_column(cursor, "normal_baseline_roi", "valid_percent_mad", "`valid_percent_mad` DOUBLE NULL")
    ensure_column(cursor, "normal_baseline_roi", "hole_percent_mad", "`hole_percent_mad` DOUBLE NULL")
    ensure_column(cursor, "normal_baseline_roi", "tilt_x_median_mm", "`tilt_x_median_mm` DOUBLE NULL")
    ensure_column(cursor, "normal_baseline_roi", "tilt_x_mad_mm", "`tilt_x_mad_mm` DOUBLE NULL")
    ensure_column(cursor, "normal_baseline_roi", "tilt_x_robust_sigma_mm", "`tilt_x_robust_sigma_mm` DOUBLE NULL")
    ensure_column(cursor, "normal_baseline_roi", "tilt_y_median_mm", "`tilt_y_median_mm` DOUBLE NULL")
    ensure_column(cursor, "normal_baseline_roi", "tilt_y_mad_mm", "`tilt_y_mad_mm` DOUBLE NULL")
    ensure_column(cursor, "normal_baseline_roi", "tilt_y_robust_sigma_mm", "`tilt_y_robust_sigma_mm` DOUBLE NULL")
    ensure_column(cursor, "normal_baseline_roi", "tilt_magnitude_median_mm", "`tilt_magnitude_median_mm` DOUBLE NULL")
    ensure_column(cursor, "normal_baseline_roi", "tilt_magnitude_mad_mm", "`tilt_magnitude_mad_mm` DOUBLE NULL")
    ensure_column(cursor, "normal_baseline_roi", "tilt_magnitude_robust_sigma_mm", "`tilt_magnitude_robust_sigma_mm` DOUBLE NULL")
    ensure_column(cursor, "normal_baseline_roi", "plane_tilt_x_median_mm", "`plane_tilt_x_median_mm` DOUBLE NULL")
    ensure_column(cursor, "normal_baseline_roi", "plane_tilt_x_mad_mm", "`plane_tilt_x_mad_mm` DOUBLE NULL")
    ensure_column(cursor, "normal_baseline_roi", "plane_tilt_x_robust_sigma_mm", "`plane_tilt_x_robust_sigma_mm` DOUBLE NULL")
    ensure_column(cursor, "normal_baseline_roi", "plane_tilt_y_median_mm", "`plane_tilt_y_median_mm` DOUBLE NULL")
    ensure_column(cursor, "normal_baseline_roi", "plane_tilt_y_mad_mm", "`plane_tilt_y_mad_mm` DOUBLE NULL")
    ensure_column(cursor, "normal_baseline_roi", "plane_tilt_y_robust_sigma_mm", "`plane_tilt_y_robust_sigma_mm` DOUBLE NULL")
    ensure_column(cursor, "normal_baseline_roi", "plane_tilt_magnitude_median_mm", "`plane_tilt_magnitude_median_mm` DOUBLE NULL")
    ensure_column(cursor, "normal_baseline_roi", "plane_tilt_magnitude_mad_mm", "`plane_tilt_magnitude_mad_mm` DOUBLE NULL")
    ensure_column(cursor, "normal_baseline_roi", "plane_tilt_magnitude_robust_sigma_mm", "`plane_tilt_magnitude_robust_sigma_mm` DOUBLE NULL")
    ensure_column(cursor, "normal_baseline_roi", "plane_angle_median_deg", "`plane_angle_median_deg` DOUBLE NULL")
    ensure_column(cursor, "normal_baseline_roi", "plane_angle_mad_deg", "`plane_angle_mad_deg` DOUBLE NULL")
    ensure_column(cursor, "normal_baseline_roi", "plane_angle_robust_sigma_deg", "`plane_angle_robust_sigma_deg` DOUBLE NULL")
    ensure_column(cursor, "roi_height_result", "logical_roi_index", "`logical_roi_index` INT NULL")
    ensure_column(cursor, "roi_height_result", "defect_status", "`defect_status` VARCHAR(50) NULL")
    ensure_column(cursor, "roi_height_result", "median_height_mm", "`median_height_mm` DOUBLE NULL")
    ensure_column(cursor, "roi_height_result", "std_height_mm", "`std_height_mm` DOUBLE NULL")
    ensure_column(cursor, "roi_height_result", "baseline_height_mm", "`baseline_height_mm` DOUBLE NULL")
    ensure_column(cursor, "roi_height_result", "difference_mm", "`difference_mm` DOUBLE NULL")
    ensure_column(cursor, "roi_height_result", "baseline_valid_percent", "`baseline_valid_percent` DOUBLE NULL")
    ensure_column(cursor, "roi_height_result", "inspection_valid_percent", "`inspection_valid_percent` DOUBLE NULL")
    ensure_column(cursor, "roi_height_result", "decision_reason", "`decision_reason` TEXT NULL")

    cursor.execute(
        """
        CREATE TABLE IF NOT EXISTS inspection_sample_summary (
            summary_id BIGINT AUTO_INCREMENT PRIMARY KEY,
            run_id BIGINT NOT NULL,
            logical_roi_index INT NOT NULL,
            part_name VARCHAR(100) NOT NULL,
            defect_status VARCHAR(50) NOT NULL,
            avg_height_mm DOUBLE NULL,
            max_height_mm DOUBLE NULL,
            std_height_mm DOUBLE NULL,
            baseline_height_mm DOUBLE NULL,
            difference_mm DOUBLE NULL,
            baseline_valid_percent DOUBLE NULL,
            inspection_valid_percent DOUBLE NULL,
            decision_reason TEXT NULL,
            created_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
            KEY idx_inspection_sample_summary_run_id (run_id),
            KEY idx_inspection_sample_summary_roi (run_id, logical_roi_index)
        ) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4
        """
    )

    cursor.execute(
        """
        CREATE TABLE IF NOT EXISTS roi_decision_detail (
            detail_id BIGINT AUTO_INCREMENT PRIMARY KEY,
            run_id BIGINT NOT NULL,
            logical_roi_index INT NOT NULL,
            detail_order INT NOT NULL DEFAULT 0,
            component_name VARCHAR(100) NOT NULL,
            item_name VARCHAR(100) NOT NULL,
            decision VARCHAR(50) NOT NULL,
            baseline_height_mm DOUBLE NULL,
            inspection_height_mm DOUBLE NULL,
            difference_mm DOUBLE NULL,
            reason TEXT NULL,
            created_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
            KEY idx_roi_decision_detail_run_id (run_id),
            KEY idx_roi_decision_detail_roi (run_id, logical_roi_index, detail_order)
        ) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4
        """
    )

    seed_default_component_rois(cursor)


def insert_existing_columns(cursor, table_name: str, values: dict):
    """테이블에 존재하는 컬럼만 골라 INSERT해서 컬럼 차이에 조금 더 안전하게 저장합니다."""
    columns = get_table_columns(cursor, table_name)
    filtered = {key: value for key, value in values.items() if key in columns}
    if not filtered:
        raise RuntimeError(f"{table_name} 테이블에 INSERT할 수 있는 컬럼이 없습니다.")

    column_sql = ", ".join(f"`{key}`" for key in filtered.keys())
    placeholder_sql = ", ".join(["%s"] * len(filtered))
    sql = f"INSERT INTO `{table_name}` ({column_sql}) VALUES ({placeholder_sql})"
    cursor.execute(sql, list(filtered.values()))
    return cursor.lastrowid


def read_json_field(field_name: str):
    """multipart/form-data 안에 들어온 JSON 문자열을 리스트로 변환합니다."""
    raw_value = request.form.get(field_name, "[]")
    try:
        parsed = json.loads(raw_value)
    except json.JSONDecodeError:
        parsed = []
    return parsed if isinstance(parsed, list) else []


def read_request_list(field_name: str, json_name: str | None = None) -> list:
    if request.is_json:
        payload = request.get_json(silent=True) or {}
        value = payload.get(json_name or field_name, [])
        return value if isinstance(value, list) else []

    return read_json_field(field_name)


def read_request_value(field_name: str, default=None):
    if request.is_json:
        payload = request.get_json(silent=True) or {}
        return payload.get(field_name, default)

    return request.form.get(field_name, default)


def json_safe(value):
    if isinstance(value, datetime):
        return value.strftime("%Y-%m-%d %H:%M:%S")
    if isinstance(value, dict):
        return {key: json_safe(item) for key, item in value.items()}
    if isinstance(value, list):
        return [json_safe(item) for item in value]
    return value


def image_folder_for_field(field_name: str) -> str:
    """이미지 종류에 따라 static/uploads 하위 폴더를 나눕니다."""
    if "left" in field_name:
        return "left"
    if "right" in field_name:
        return "right"
    if "disparity" in field_name:
        return "disparity"
    if "depth" in field_name:
        return "depth"
    return "depth"


def save_uploaded_images(run_id: int) -> list[dict]:
    """MFC가 전송한 PNG 파일을 저장하고 DB에 넣을 이미지 경로를 반환합니다."""
    upload_root = get_upload_root()
    timestamp = datetime.now().strftime("%Y%m%d_%H%M%S")

    image_rows = []
    for field_name, uploaded_file in request.files.items():
        if not uploaded_file or not uploaded_file.filename:
            continue

        safe_name = secure_filename(uploaded_file.filename)
        if not safe_name:
            safe_name = f"{field_name}.png"

        image_folder = upload_root / image_folder_for_field(field_name) / f"run_{run_id}_{timestamp}"
        image_folder.mkdir(parents=True, exist_ok=True)

        save_path = image_folder / safe_name
        uploaded_file.save(save_path)

        # DB에는 static 기준 상대 경로를 저장합니다.
        # 예: uploads/depth/run_3_20260423_223000/run_1_depth_bilateral.png
        relative_path = save_path.relative_to(STATIC_DIR).as_posix()
        image_rows.append(
            {
                "run_id": run_id,
                "image_type": field_name,
                "file_path": relative_path,
            }
        )

    return image_rows


def save_uploaded_baseline_images(baseline_id: int) -> dict[str, str]:
    upload_root = get_upload_root()
    timestamp = datetime.now().strftime("%Y%m%d_%H%M%S")
    image_folder = upload_root / "baseline" / f"baseline_{baseline_id}_{timestamp}"
    image_folder.mkdir(parents=True, exist_ok=True)

    saved_paths = {}
    for field_name, uploaded_file in request.files.items():
        if not uploaded_file or not uploaded_file.filename:
            continue

        safe_name = secure_filename(uploaded_file.filename)
        if not safe_name:
            safe_name = f"{field_name}.png"

        save_path = image_folder / safe_name
        uploaded_file.save(save_path)
        saved_paths[field_name] = save_path.relative_to(STATIC_DIR).as_posix()

    return saved_paths


def attach_image_urls(image_rows: list[dict]) -> list[dict]:
    """static/uploads 신규 경로와 예전 uploads 경로를 모두 화면에서 볼 수 있게 변환합니다."""
    for image in image_rows:
        file_path = (image.get("file_path") or "").replace("\\", "/")
        static_path = file_path.removeprefix("static/")

        if (STATIC_DIR / static_path).exists():
            image["image_url"] = url_for("static", filename=static_path)
        elif file_path.startswith("uploads/"):
            legacy_filename = file_path.removeprefix("uploads/")
            image["image_url"] = url_for("uploaded_file", filename=legacy_filename)
        else:
            image["image_url"] = ""

    return image_rows


def display_board_name(board_name: str | None) -> str:
    return DEFAULT_BOARD_NAME if board_name in LEGACY_BOARD_NAMES else board_name


def board_lookup_names(board_name: str | None) -> list[str]:
    names = [board_name or DEFAULT_BOARD_NAME]
    if display_board_name(board_name) == DEFAULT_BOARD_NAME:
        names.extend(name for name in LEGACY_BOARD_NAMES if name)
    seen = set()
    return [name for name in names if not (name in seen or seen.add(name))]


def image_by_type(image_rows: list[dict], *image_types: str) -> dict | None:
    requested = set(image_types)
    for image in image_rows:
        if image.get("image_type") in requested and image.get("image_url"):
            return image
    return None


def group_images_by_type(image_rows: list[dict]) -> dict[str, dict]:
    return {image.get("image_type", ""): image for image in image_rows}


def build_roi_gallery(image_rows: list[dict], max_roi: int = 6) -> list[dict]:
    by_type = group_images_by_type(image_rows)
    gallery = []
    for roi_index in range(1, max_roi + 1):
        prefix = f"roi_{roi_index}_"
        gallery.append(
            {
                "index": roi_index,
                "board_overview": by_type.get(prefix + "board_overview"),
                "crop": by_type.get(prefix + "crop"),
                "normal_roi": by_type.get(prefix + "normal_roi"),
                "histogram": by_type.get(prefix + "histogram"),
                "x_profile": by_type.get(prefix + "x_profile"),
                "y_profile": by_type.get(prefix + "y_profile"),
            }
        )
    return gallery


def compact_note(note: str | None) -> str:
    if not note:
        return ""

    try:
        payload = json.loads(note)
    except (TypeError, json.JSONDecodeError):
        return note[:120]

    parts = []
    run_index = payload.get("run_index")
    if run_index not in (None, ""):
        parts.append(f"Run {run_index}")
    if payload.get("sample_label"):
        parts.append(str(payload["sample_label"]))
    if payload.get("sgbm_elapsed_ms"):
        parts.append(f"SGBM {payload['sgbm_elapsed_ms']} ms")
    if payload.get("plane_correction_applied") not in (None, ""):
        plane = "ON" if str(payload["plane_correction_applied"]) == "1" else "OFF"
        parts.append(f"Plane {plane}")
    return " / ".join(parts)


def prepare_run_display(run: dict | None) -> dict | None:
    if not run:
        return run
    run["display_board_name"] = display_board_name(run.get("board_name"))
    run["short_note"] = compact_note(run.get("note"))
    return run


def needs_mysql_password() -> bool:
    return not bool(get_current_mysql_password())


def safe_next_url(value: str | None) -> str:
    if value and value.startswith("/") and not value.startswith("//"):
        return value
    return url_for("results")


@app.before_request
def require_mysql_password():
    if request.endpoint in {"health", "db_login", "static", "uploaded_file"}:
        return None

    if not needs_mysql_password():
        return None

    if request.path.startswith("/api/"):
        return jsonify(
            {
                "error": "mysql password required",
                "login_url": url_for("db_login", _external=True),
            }
        ), 401

    next_url = request.full_path if request.query_string else request.path
    return redirect(url_for("db_login", next=next_url))


@app.route("/db-login", methods=["GET", "POST"])
def db_login():
    global RUNTIME_MYSQL_PASSWORD

    next_url = safe_next_url(request.values.get("next"))
    error_message = ""

    if request.method == "POST":
        password = request.form.get("mysql_password", "")
        try:
            connection = test_db_password(password)
            cursor = connection.cursor()
            ensure_baseline_schema(cursor)
            cursor.execute("SELECT 1")
            cursor.fetchone()
            connection.commit()
            cursor.close()
            connection.close()
        except mysql.connector.Error as error:
            error_message = f"MySQL connection failed: {error}"
        else:
            RUNTIME_MYSQL_PASSWORD = password
            session["mysql_password_ready"] = True
            return redirect(next_url)

    return render_template(
        "db_login.html",
        error_message=error_message,
        next_url=next_url,
        mysql_host=os.getenv("MYSQL_HOST", "127.0.0.1"),
        mysql_port=os.getenv("MYSQL_PORT", "3306"),
        mysql_user=os.getenv("MYSQL_USER", "root"),
        mysql_database=os.getenv("MYSQL_DATABASE", "disparity_inspection"),
    )


@app.get("/health")
def health():
    """Flask 서버가 켜져 있는지 확인하는 테스트 주소입니다."""
    return jsonify({"status": "ok"})


@app.post("/api/inspection")
def receive_inspection():
    """MFC 검사 프로그램이 호출하는 업로드 API입니다."""
    metrics = read_json_field("metrics_json")
    roi_results = read_json_field("roi_results_json")
    defect_results = read_json_field("defect_results_json")
    sample_summary_rows = read_json_field("sample_summary_json")
    roi_decision_details = read_json_field("roi_decision_details_json")

    board_name = request.form.get("board_name", DEFAULT_BOARD_NAME)
    algorithm_name = request.form.get("algorithm_name", "stereo vision")
    result_status = request.form.get("result_status", "PASS")
    baseline_id = request.form.get("baseline_id") or None
    sample_label = request.form.get("sample_label") or None

    note_data = {
        "run_index": request.form.get("run_index"),
        "baseline_id": baseline_id,
        "sample_label": sample_label,
        "roi": {
            "x": request.form.get("roi_x"),
            "y": request.form.get("roi_y"),
            "w": request.form.get("roi_w"),
            "h": request.form.get("roi_h"),
        },
        "board_disparity_estimate": request.form.get("board_disparity_estimate"),
        "board_y_alignment_error": request.form.get("board_y_alignment_error"),
        "sgbm_elapsed_ms": request.form.get("sgbm_elapsed_ms"),
        "plane_correction_applied": request.form.get("plane_correction_applied"),
        "metrics": metrics,
        "defects": defect_results,
        "sample_summary": sample_summary_rows,
        "roi_decision_details": roi_decision_details,
    }

    connection = get_db_connection()
    cursor = connection.cursor()

    try:
        ensure_baseline_schema(cursor)
        run_id = insert_existing_columns(
            cursor,
            "inspection_run",
            {
                "board_name": board_name,
                "algorithm_name": algorithm_name,
                "result_status": result_status,
                "baseline_id": baseline_id,
                "sample_label": sample_label,
                "defect_summary": json.dumps(defect_results, ensure_ascii=False),
                "sample_summary_json": json.dumps(sample_summary_rows, ensure_ascii=False),
                "roi_decision_detail_json": json.dumps(roi_decision_details, ensure_ascii=False),
                "inspected_at": datetime.now(),
                "note": json.dumps(note_data, ensure_ascii=False),
            },
        )

        for roi in roi_results:
            insert_existing_columns(
                cursor,
                "roi_height_result",
                {
                    "run_id": run_id,
                    "logical_roi_index": roi.get("logical_roi_index"),
                    "part_name": roi.get("part_name"),
                    "defect_status": roi.get("defect_status"),
                    "avg_height_mm": roi.get("avg_height_mm"),
                    "median_height_mm": roi.get("median_height_mm"),
                    "std_height_mm": roi.get("std_height_mm"),
                    "max_height_mm": roi.get("max_height_mm"),
                    "valid_percent": roi.get("valid_percent"),
                    "hole_percent": roi.get("hole_percent"),
                    "baseline_height_mm": roi.get("baseline_height_mm"),
                    "difference_mm": roi.get("difference_mm"),
                    "baseline_valid_percent": roi.get("baseline_valid_percent"),
                    "inspection_valid_percent": roi.get("inspection_valid_percent"),
                    "decision_reason": roi.get("decision_reason"),
                    "created_at": datetime.now(),
                },
            )

        for summary in sample_summary_rows:
            insert_existing_columns(
                cursor,
                "inspection_sample_summary",
                {
                    "run_id": run_id,
                    "logical_roi_index": summary.get("logical_roi_index"),
                    "part_name": summary.get("part_name"),
                    "defect_status": summary.get("defect_status"),
                    "avg_height_mm": summary.get("avg_height_mm"),
                    "max_height_mm": summary.get("max_height_mm"),
                    "std_height_mm": summary.get("std_height_mm"),
                    "baseline_height_mm": summary.get("baseline_height_mm"),
                    "difference_mm": summary.get("difference_mm"),
                    "baseline_valid_percent": summary.get("baseline_valid_percent"),
                    "inspection_valid_percent": summary.get("inspection_valid_percent"),
                    "decision_reason": summary.get("decision_reason"),
                    "created_at": datetime.now(),
                },
            )

        for detail in roi_decision_details:
            insert_existing_columns(
                cursor,
                "roi_decision_detail",
                {
                    "run_id": run_id,
                    "logical_roi_index": detail.get("logical_roi_index"),
                    "detail_order": detail.get("detail_order"),
                    "component_name": detail.get("component_name"),
                    "item_name": detail.get("item_name"),
                    "decision": detail.get("decision"),
                    "baseline_height_mm": detail.get("baseline_height_mm"),
                    "inspection_height_mm": detail.get("inspection_height_mm"),
                    "difference_mm": detail.get("difference_mm"),
                    "reason": detail.get("reason"),
                    "created_at": datetime.now(),
                },
            )

        image_rows = save_uploaded_images(run_id)
        for image_row in image_rows:
            insert_existing_columns(cursor, "inspection_image", image_row)

        for defect in defect_results:
            insert_existing_columns(
                cursor,
                "defect_result",
                {
                    "run_id": run_id,
                    "baseline_id": baseline_id,
                    "component_code": defect.get("component_code") or defect.get("part_name") or "",
                    "component_name": defect.get("component_name") or defect.get("part_name") or "",
                    "defect_type": defect.get("defect_type") or "REVIEW",
                    "defect_score": defect.get("defect_score"),
                    "measured_mean_height_mm": defect.get("mean_height_mm"),
                    "measured_median_height_mm": defect.get("median_height_mm"),
                    "measured_std_height_mm": defect.get("std_height_mm"),
                    "measured_max_height_mm": defect.get("max_height_mm"),
                    "valid_percent": defect.get("valid_percent"),
                    "hole_percent": defect.get("hole_percent"),
                    "threshold_mm": defect.get("threshold_mm"),
                    "measurement_json": json.dumps(defect, ensure_ascii=False),
                    "note": defect.get("note"),
                },
            )

        connection.commit()
    except Exception:
        connection.rollback()
        raise
    finally:
        cursor.close()
        connection.close()

    return jsonify(
        {
            "status": "ok",
            "run_id": run_id,
            "roi_count": len(roi_results),
            "defect_count": len(defect_results),
            "summary_count": len(sample_summary_rows),
            "decision_detail_count": len(roi_decision_details),
            "image_count": len(image_rows),
        }
    )


@app.post("/api/component-rois")
def save_component_rois():
    board_name = read_request_value("board_name", DEFAULT_BOARD_NAME)
    rois = read_request_list("rois_json", "rois")

    connection = get_db_connection()
    cursor = connection.cursor()

    try:
        ensure_baseline_schema(cursor)
        cursor.execute(
            "UPDATE component_roi_definition SET is_active = 0 WHERE board_name = %s",
            (board_name,),
        )
        saved = 0
        for roi in rois:
            component_code = roi.get("component_code") or roi.get("component_name") or f"ROI_{saved + 1}"
            component_name = roi.get("component_name") or component_code
            cursor.execute(
                """
                INSERT INTO component_roi_definition (
                    board_name, component_code, component_name,
                    roi_x, roi_y, roi_w, roi_h, coordinate_space, is_active, note
                )
                VALUES (%s, %s, %s, %s, %s, %s, %s, %s, 1, %s)
                ON DUPLICATE KEY UPDATE
                    component_name = VALUES(component_name),
                    roi_x = VALUES(roi_x),
                    roi_y = VALUES(roi_y),
                    roi_w = VALUES(roi_w),
                    roi_h = VALUES(roi_h),
                    coordinate_space = VALUES(coordinate_space),
                    is_active = 1,
                    note = VALUES(note)
                """,
                (
                    board_name,
                    component_code,
                    component_name,
                    roi.get("roi_x", 0),
                    roi.get("roi_y", 0),
                    roi.get("roi_w", 0),
                    roi.get("roi_h", 0),
                    roi.get("coordinate_space", "warped_board_640x360"),
                    json.dumps(roi, ensure_ascii=False),
                ),
            )
            saved += 1

        connection.commit()
    except Exception:
        connection.rollback()
        raise
    finally:
        cursor.close()
        connection.close()

    return jsonify({"status": "ok", "board_name": board_name, "roi_count": saved})


@app.get("/api/baseline/active")
def get_active_baseline():
    board_name = request.args.get("board_name", DEFAULT_BOARD_NAME).strip()
    lookup_names = board_lookup_names(board_name)

    connection = get_db_connection()
    cursor = connection.cursor(dictionary=True)

    try:
        ensure_baseline_schema(cursor)
        cursor.execute(
            f"""
            SELECT *
            FROM normal_baseline
            WHERE board_name IN ({", ".join(["%s"] * len(lookup_names))}) AND is_active = 1
            ORDER BY baseline_version DESC, baseline_id DESC
            LIMIT 1
            """,
            lookup_names,
        )
        baseline = cursor.fetchone()

        roi_rows = []
        if baseline:
            cursor.execute(
                """
                SELECT *
                FROM normal_baseline_roi
                WHERE baseline_id = %s
                ORDER BY baseline_roi_id
                """,
                (baseline["baseline_id"],),
            )
            roi_rows = cursor.fetchall()

        cursor.execute(
            f"""
            SELECT component_code, component_name, roi_x, roi_y, roi_w, roi_h, coordinate_space
            FROM component_roi_definition
            WHERE board_name IN ({", ".join(["%s"] * len(lookup_names))}) AND is_active = 1
            ORDER BY roi_id
            """,
            lookup_names,
        )
        component_rois = cursor.fetchall()
    finally:
        cursor.close()
        connection.close()

    return jsonify(
        json_safe(
            {
                "status": "ok",
                "board_name": board_name,
                "baseline": baseline,
                "roi_baselines": roi_rows,
                "component_rois": component_rois,
            }
        )
    )


@app.post("/api/baseline")
def save_normal_baseline():
    board_name = read_request_value("board_name", DEFAULT_BOARD_NAME)
    sample_count = int(read_request_value("sample_count", 0) or 0)
    board_roi_json = read_request_value("board_roi_json", "{}")
    roi_signature = read_request_value("roi_signature", "")
    calibration_file = read_request_value("calibration_file", "")
    image_width = read_request_value("image_width", None)
    image_height = read_request_value("image_height", None)
    roi_rows = read_request_list("roi_baselines_json", "roi_baselines")

    connection = get_db_connection()
    cursor = connection.cursor()

    try:
        ensure_baseline_schema(cursor)
        cursor.execute(
            "SELECT COALESCE(MAX(baseline_version), 0) + 1 FROM normal_baseline WHERE board_name = %s",
            (board_name,),
        )
        baseline_version = cursor.fetchone()[0]

        cursor.execute("UPDATE normal_baseline SET is_active = 0 WHERE board_name = %s", (board_name,))
        cursor.execute(
            """
            INSERT INTO normal_baseline (
                board_name, baseline_version, sample_count, is_active,
                calibration_file, image_width, image_height, board_roi_json, roi_signature, note
            )
            VALUES (%s, %s, %s, 1, %s, %s, %s, %s, %s, %s)
            """,
            (
                board_name,
                baseline_version,
                sample_count,
                calibration_file,
                image_width,
                image_height,
                board_roi_json,
                roi_signature,
                json.dumps({"roi_count": len(roi_rows)}, ensure_ascii=False),
            ),
        )
        baseline_id = cursor.lastrowid

        saved_paths = save_uploaded_baseline_images(baseline_id)
        warped_path = saved_paths.get("baseline_warped_board") or saved_paths.get("warped_board_left")
        depth_path = saved_paths.get("baseline_depth_bilateral") or saved_paths.get("depth_bilateral")
        cursor.execute(
            """
            UPDATE normal_baseline
            SET reference_warped_image_path = %s,
                reference_depth_image_path = %s
            WHERE baseline_id = %s
            """,
            (warped_path, depth_path, baseline_id),
        )

        for roi in roi_rows:
            insert_existing_columns(
                cursor,
                "normal_baseline_roi",
                {
                    "baseline_id": baseline_id,
                    "component_code": roi.get("component_code") or roi.get("component_name") or "",
                    "component_name": roi.get("component_name") or roi.get("component_code") or "",
                    "roi_x": roi.get("roi_x", 0),
                    "roi_y": roi.get("roi_y", 0),
                    "roi_w": roi.get("roi_w", 0),
                    "roi_h": roi.get("roi_h", 0),
                    "mean_height_mm": roi.get("mean_height_mm"),
                    "median_height_mm": roi.get("median_height_mm"),
                    "std_height_mm": roi.get("std_height_mm"),
                    "mad_height_mm": roi.get("mad_height_mm"),
                    "robust_sigma_mm": roi.get("robust_sigma_mm"),
                    "max_height_mm": roi.get("max_height_mm"),
                    "valid_percent_mean": roi.get("valid_percent_mean"),
                    "valid_percent_mad": roi.get("valid_percent_mad"),
                    "hole_percent_mean": roi.get("hole_percent_mean"),
                    "hole_percent_mad": roi.get("hole_percent_mad"),
                    "tilt_x_median_mm": roi.get("tilt_x_median_mm"),
                    "tilt_x_mad_mm": roi.get("tilt_x_mad_mm"),
                    "tilt_x_robust_sigma_mm": roi.get("tilt_x_robust_sigma_mm"),
                    "tilt_y_median_mm": roi.get("tilt_y_median_mm"),
                    "tilt_y_mad_mm": roi.get("tilt_y_mad_mm"),
                    "tilt_y_robust_sigma_mm": roi.get("tilt_y_robust_sigma_mm"),
                    "tilt_magnitude_median_mm": roi.get("tilt_magnitude_median_mm"),
                    "tilt_magnitude_mad_mm": roi.get("tilt_magnitude_mad_mm"),
                    "tilt_magnitude_robust_sigma_mm": roi.get("tilt_magnitude_robust_sigma_mm"),
                    "plane_tilt_x_median_mm": roi.get("plane_tilt_x_median_mm"),
                    "plane_tilt_x_mad_mm": roi.get("plane_tilt_x_mad_mm"),
                    "plane_tilt_x_robust_sigma_mm": roi.get("plane_tilt_x_robust_sigma_mm"),
                    "plane_tilt_y_median_mm": roi.get("plane_tilt_y_median_mm"),
                    "plane_tilt_y_mad_mm": roi.get("plane_tilt_y_mad_mm"),
                    "plane_tilt_y_robust_sigma_mm": roi.get("plane_tilt_y_robust_sigma_mm"),
                    "plane_tilt_magnitude_median_mm": roi.get("plane_tilt_magnitude_median_mm"),
                    "plane_tilt_magnitude_mad_mm": roi.get("plane_tilt_magnitude_mad_mm"),
                    "plane_tilt_magnitude_robust_sigma_mm": roi.get("plane_tilt_magnitude_robust_sigma_mm"),
                    "plane_angle_median_deg": roi.get("plane_angle_median_deg"),
                    "plane_angle_mad_deg": roi.get("plane_angle_mad_deg"),
                    "plane_angle_robust_sigma_deg": roi.get("plane_angle_robust_sigma_deg"),
                    "histogram_json": json.dumps(roi.get("histogram", []), ensure_ascii=False),
                    "profile_json": json.dumps(roi.get("profile", []), ensure_ascii=False),
                },
            )

        connection.commit()
    except Exception:
        connection.rollback()
        raise
    finally:
        cursor.close()
        connection.close()

    return jsonify(
        {
            "status": "ok",
            "baseline_id": baseline_id,
            "baseline_version": baseline_version,
            "sample_count": sample_count,
            "roi_count": len(roi_rows),
        }
    )


@app.get("/")
def home():
    """첫 화면은 바로 검사 결과 목록으로 이동합니다."""
    return redirect(url_for("results"))


@app.get("/results")
def results():
    """검사 결과 목록을 검색, 필터, 정렬해서 보여줍니다."""
    search = request.args.get("search", "").strip()
    status = request.args.get("status", "").strip()
    sort = request.args.get("sort", "latest").strip()

    order_map = {
        "latest": "r.inspected_at DESC, r.run_id DESC",
        "oldest": "r.inspected_at ASC, r.run_id ASC",
        "max_height": "max_height_mm DESC, r.run_id DESC",
    }
    order_sql = order_map.get(sort, order_map["latest"])

    connection = get_db_connection()
    cursor = connection.cursor(dictionary=True)
    ensure_baseline_schema(cursor)

    sql = f"""
        SELECT
            r.run_id,
            r.board_name,
            r.algorithm_name,
            r.result_status,
            r.sample_label,
            r.inspected_at,
            ROUND(AVG(h.avg_height_mm), 2) AS avg_height_mm,
            ROUND(MAX(h.max_height_mm), 2) AS max_height_mm,
            COUNT(DISTINCT s.summary_id) AS roi_count,
            COUNT(DISTINCT
                CASE
                    WHEN s.defect_status IS NOT NULL
                     AND s.defect_status NOT IN ('정상', 'OK')
                    THEN s.summary_id
                END
            ) AS defect_count
        FROM inspection_run r
        LEFT JOIN roi_height_result h
            ON r.run_id = h.run_id
        LEFT JOIN inspection_sample_summary s
            ON r.run_id = s.run_id
        WHERE 1=1
    """
    params = []

    if search:
        if search.lower() in DEFAULT_BOARD_NAME.lower():
            lookup_names = board_lookup_names(DEFAULT_BOARD_NAME)
            placeholders = ", ".join(["%s"] * len(lookup_names))
            sql += f" AND (r.board_name LIKE %s OR r.board_name IN ({placeholders}))"
            params.append(f"%{search}%")
            params.extend(lookup_names)
        else:
            sql += " AND r.board_name LIKE %s"
            params.append(f"%{search}%")

    if status:
        sql += " AND r.result_status = %s"
        params.append(status)

    sql += """
        GROUP BY
            r.run_id, r.board_name, r.algorithm_name, r.result_status, r.sample_label, r.inspected_at
    """
    sql += f" ORDER BY {order_sql}"

    cursor.execute(sql, params)
    rows = cursor.fetchall()

    run_ids = [row["run_id"] for row in rows]
    images_by_run: dict[int, list[dict]] = {}
    if run_ids:
        placeholders = ", ".join(["%s"] * len(run_ids))
        cursor.execute(
            f"""
            SELECT image_id, run_id, image_type, file_path
            FROM inspection_image
            WHERE run_id IN ({placeholders})
              AND image_type IN ('final_depth_map', 'depth_bilateral', 'warped_board_left')
            ORDER BY image_id
            """,
            run_ids,
        )
        for image in attach_image_urls(cursor.fetchall()):
            images_by_run.setdefault(image["run_id"], []).append(image)

    cursor.close()
    connection.close()

    for row in rows:
        prepare_run_display(row)
        row["thumbnail"] = image_by_type(
            images_by_run.get(row["run_id"], []),
            "final_depth_map",
            "depth_bilateral",
            "warped_board_left",
        )
        if row.get("inspected_at") is not None:
            row["inspected_at"] = row["inspected_at"].strftime("%Y-%m-%d %H:%M:%S")
        row["defect_count"] = int(row.get("defect_count") or 0)
        row["roi_count"] = int(row.get("roi_count") or 0)

    return render_template(
        "results.html",
        rows=rows,
        search=search,
        status=status,
        sort=sort,
    )


@app.get("/results/<int:run_id>")
def detail(run_id):
    """검사 1건의 기본 정보, ROI 높이값, 이미지를 보여줍니다."""
    connection = get_db_connection()
    cursor = connection.cursor(dictionary=True)

    ensure_baseline_schema(cursor)
    cursor.execute(
        """
        SELECT
            run_id,
            board_name,
            algorithm_name,
            result_status,
            inspected_at,
            baseline_id,
            sample_label,
            note
        FROM inspection_run
        WHERE run_id = %s
        """,
        (run_id,),
    )
    run = cursor.fetchone()

    cursor.execute(
        """
        SELECT
            roi_result_id,
            logical_roi_index,
            part_name,
            defect_status,
            avg_height_mm,
            std_height_mm,
            max_height_mm,
            valid_percent,
            hole_percent,
            baseline_height_mm,
            difference_mm,
            decision_reason
        FROM roi_height_result
        WHERE run_id = %s
        ORDER BY roi_result_id
        """,
        (run_id,),
    )
    roi_rows = cursor.fetchall()

    cursor.execute(
        """
        SELECT
            summary_id,
            logical_roi_index,
            part_name,
            defect_status,
            avg_height_mm,
            max_height_mm,
            std_height_mm,
            baseline_height_mm,
            difference_mm,
            baseline_valid_percent,
            inspection_valid_percent,
            decision_reason
        FROM inspection_sample_summary
        WHERE run_id = %s
        ORDER BY logical_roi_index, summary_id
        """,
        (run_id,),
    )
    summary_rows = cursor.fetchall()

    cursor.execute(
        """
        SELECT
            detail_id,
            logical_roi_index,
            detail_order,
            component_name,
            item_name,
            decision,
            baseline_height_mm,
            inspection_height_mm,
            difference_mm,
            reason
        FROM roi_decision_detail
        WHERE run_id = %s
        ORDER BY logical_roi_index, detail_order, detail_id
        """,
        (run_id,),
    )
    decision_rows = cursor.fetchall()

    cursor.execute(
        """
        SELECT
            image_id,
            image_type,
            file_path
        FROM inspection_image
        WHERE run_id = %s
        ORDER BY image_id
        """,
        (run_id,),
    )
    image_rows = attach_image_urls(cursor.fetchall())

    cursor.execute(
        """
        SELECT
            defect_result_id,
            component_code,
            component_name,
            defect_type,
            defect_score,
            measured_mean_height_mm,
            measured_median_height_mm,
            threshold_mm,
            valid_percent,
            hole_percent,
            note
        FROM defect_result
        WHERE run_id = %s
        ORDER BY defect_result_id
        """,
        (run_id,),
    )
    defect_rows = cursor.fetchall()

    cursor.close()
    connection.close()

    prepare_run_display(run)
    if run and run.get("inspected_at") is not None:
        run["inspected_at"] = run["inspected_at"].strftime("%Y-%m-%d %H:%M:%S")

    if not summary_rows:
        summary_rows = []
        for index, roi in enumerate(roi_rows, start=1):
            summary_rows.append(
                {
                    "logical_roi_index": roi.get("logical_roi_index") or index,
                    "part_name": roi.get("part_name"),
                    "defect_status": roi.get("defect_status") or (run.get("result_status") if run else ""),
                    "avg_height_mm": roi.get("avg_height_mm"),
                    "max_height_mm": roi.get("max_height_mm"),
                    "std_height_mm": roi.get("std_height_mm"),
                    "baseline_height_mm": roi.get("baseline_height_mm"),
                    "difference_mm": roi.get("difference_mm"),
                    "decision_reason": roi.get("decision_reason"),
                }
            )

    details_by_roi: dict[int, list[dict]] = {}
    for detail_row in decision_rows:
        details_by_roi.setdefault(detail_row.get("logical_roi_index") or 0, []).append(detail_row)

    gallery_by_roi = {item["index"]: item for item in build_roi_gallery(image_rows)}
    component_sections = []
    for summary in summary_rows:
        logical_index = summary.get("logical_roi_index") or len(component_sections) + 1
        component_sections.append(
            {
                "index": logical_index,
                "summary": summary,
                "details": details_by_roi.get(logical_index, []),
                "images": gallery_by_roi.get(logical_index, {}),
            }
        )

    primary_images = {
        "final_depth": image_by_type(image_rows, "final_depth_map", "depth_bilateral"),
        "board": image_by_type(image_rows, "warped_board_left", "rectified_left"),
        "heatmap": image_by_type(image_rows, "height_error_heatmap", "depth_plane", "depth_gaussian"),
    }

    return render_template(
        "detail.html",
        run=run,
        roi_rows=roi_rows,
        summary_rows=summary_rows,
        decision_rows=decision_rows,
        component_sections=component_sections,
        primary_images=primary_images,
        image_rows=image_rows,
        defect_rows=defect_rows,
    )


@app.get("/api/mfc/history")
def api_mfc_history():
    """MFC child view가 검사 이력 리스트를 JSON으로 조회합니다."""
    connection = get_db_connection()
    cursor = connection.cursor(dictionary=True)

    ensure_baseline_schema(cursor)
    cursor.execute(
        """
        SELECT
            r.run_id,
            r.board_name,
            r.algorithm_name,
            r.result_status,
            r.sample_label,
            r.inspected_at,
            ROUND(AVG(h.avg_height_mm), 2) AS avg_height_mm,
            ROUND(MAX(h.max_height_mm), 2) AS max_height_mm
        FROM inspection_run r
        LEFT JOIN roi_height_result h
            ON r.run_id = h.run_id
        GROUP BY
            r.run_id, r.board_name, r.algorithm_name, r.result_status, r.sample_label, r.inspected_at
        ORDER BY r.inspected_at DESC, r.run_id DESC
        LIMIT 200
        """
    )
    rows = cursor.fetchall()

    cursor.close()
    connection.close()

    for row in rows:
        if row.get("inspected_at") is not None:
            row["inspected_at"] = row["inspected_at"].strftime("%Y-%m-%d %H:%M:%S")

    return jsonify({"rows": rows})


@app.get("/api/mfc/history/<int:run_id>")
def api_mfc_history_detail(run_id):
    """MFC child view가 선택한 검사 1건의 상세 내역을 JSON으로 조회합니다."""
    connection = get_db_connection()
    cursor = connection.cursor(dictionary=True)

    ensure_baseline_schema(cursor)
    cursor.execute(
        """
        SELECT
            run_id,
            board_name,
            algorithm_name,
            result_status,
            inspected_at,
            baseline_id,
            sample_label,
            note
        FROM inspection_run
        WHERE run_id = %s
        """,
        (run_id,),
    )
    run = cursor.fetchone()

    if run is None:
        cursor.close()
        connection.close()
        return jsonify({"error": "not found", "run_id": run_id}), 404

    cursor.execute(
        """
        SELECT
            roi_result_id,
            logical_roi_index,
            part_name,
            defect_status,
            avg_height_mm,
            median_height_mm,
            std_height_mm,
            max_height_mm,
            valid_percent,
            hole_percent,
            baseline_height_mm,
            difference_mm,
            baseline_valid_percent,
            inspection_valid_percent,
            decision_reason
        FROM roi_height_result
        WHERE run_id = %s
        ORDER BY roi_result_id
        """,
        (run_id,),
    )
    roi_results = cursor.fetchall()

    cursor.execute(
        """
        SELECT
            summary_id,
            logical_roi_index,
            part_name,
            defect_status,
            avg_height_mm,
            max_height_mm,
            std_height_mm,
            baseline_height_mm,
            difference_mm,
            baseline_valid_percent,
            inspection_valid_percent,
            decision_reason
        FROM inspection_sample_summary
        WHERE run_id = %s
        ORDER BY logical_roi_index, summary_id
        """,
        (run_id,),
    )
    summary_rows = cursor.fetchall()

    cursor.execute(
        """
        SELECT
            detail_id,
            logical_roi_index,
            detail_order,
            component_name,
            item_name,
            decision,
            baseline_height_mm,
            inspection_height_mm,
            difference_mm,
            reason
        FROM roi_decision_detail
        WHERE run_id = %s
        ORDER BY logical_roi_index, detail_order, detail_id
        """,
        (run_id,),
    )
    decision_details = cursor.fetchall()

    cursor.execute(
        """
        SELECT
            image_id,
            image_type,
            file_path
        FROM inspection_image
        WHERE run_id = %s
        ORDER BY image_id
        """,
        (run_id,),
    )
    image_rows = attach_image_urls(cursor.fetchall())

    cursor.execute(
        """
        SELECT
            defect_result_id,
            component_code,
            component_name,
            defect_type,
            defect_score,
            measured_mean_height_mm,
            measured_median_height_mm,
            threshold_mm,
            valid_percent,
            hole_percent,
            note
        FROM defect_result
        WHERE run_id = %s
        ORDER BY defect_result_id
        """,
        (run_id,),
    )
    defects = cursor.fetchall()

    cursor.close()
    connection.close()

    if run.get("inspected_at") is not None:
        run["inspected_at"] = run["inspected_at"].strftime("%Y-%m-%d %H:%M:%S")

    return jsonify(
        {
            "run": run,
            "roi_results": roi_results,
            "summary_rows": summary_rows,
            "decision_details": decision_details,
            "defects": defects,
            "images": image_rows,
        }
    )


@app.get("/compare")
def compare():
    """검사 결과 2건의 ROI 높이값을 나란히 비교합니다."""
    left_id = request.args.get("left", type=int)
    right_id = request.args.get("right", type=int)

    if not left_id or not right_id:
        return "비교할 run_id 두 개가 필요합니다. 예: /compare?left=1&right=2", 400

    connection = get_db_connection()
    cursor = connection.cursor(dictionary=True)
    ensure_baseline_schema(cursor)

    cursor.execute(
        """
        SELECT run_id, board_name, algorithm_name, result_status, sample_label, inspected_at
        FROM inspection_run
        WHERE run_id = %s
        """,
        (left_id,),
    )
    left_run = cursor.fetchone()

    cursor.execute(
        """
        SELECT run_id, board_name, algorithm_name, result_status, sample_label, inspected_at
        FROM inspection_run
        WHERE run_id = %s
        """,
        (right_id,),
    )
    right_run = cursor.fetchone()

    cursor.execute(
        """
        SELECT
            logical_roi_index,
            part_name,
            defect_status,
            avg_height_mm,
            max_height_mm,
            std_height_mm,
            baseline_height_mm,
            difference_mm,
            decision_reason
        FROM inspection_sample_summary
        WHERE run_id = %s
        ORDER BY logical_roi_index, summary_id
        """,
        (left_id,),
    )
    left_roi = cursor.fetchall()

    cursor.execute(
        """
        SELECT
            logical_roi_index,
            part_name,
            defect_status,
            avg_height_mm,
            max_height_mm,
            std_height_mm,
            baseline_height_mm,
            difference_mm,
            decision_reason
        FROM inspection_sample_summary
        WHERE run_id = %s
        ORDER BY logical_roi_index, summary_id
        """,
        (right_id,),
    )
    right_roi = cursor.fetchall()

    if not left_roi:
        cursor.execute(
            """
            SELECT
                logical_roi_index,
                part_name,
                defect_status,
                avg_height_mm,
                max_height_mm,
                std_height_mm,
                baseline_height_mm,
                difference_mm,
                decision_reason
            FROM roi_height_result
            WHERE run_id = %s
            ORDER BY roi_result_id
            """,
            (left_id,),
        )
        left_roi = cursor.fetchall()

    if not right_roi:
        cursor.execute(
            """
            SELECT
                logical_roi_index,
                part_name,
                defect_status,
                avg_height_mm,
                max_height_mm,
                std_height_mm,
                baseline_height_mm,
                difference_mm,
                decision_reason
            FROM roi_height_result
            WHERE run_id = %s
            ORDER BY roi_result_id
            """,
            (right_id,),
        )
        right_roi = cursor.fetchall()

    cursor.execute(
        """
        SELECT image_id, run_id, image_type, file_path
        FROM inspection_image
        WHERE run_id IN (%s, %s)
        ORDER BY image_id
        """,
        (left_id, right_id),
    )
    compare_images: dict[int, list[dict]] = {}
    for image in attach_image_urls(cursor.fetchall()):
        compare_images.setdefault(image["run_id"], []).append(image)

    cursor.close()
    connection.close()

    for run in (left_run, right_run):
        prepare_run_display(run)
        if run and run.get("inspected_at") is not None:
            run["inspected_at"] = run["inspected_at"].strftime("%Y-%m-%d %H:%M:%S")

    left_primary = image_by_type(compare_images.get(left_id, []), "final_depth_map", "depth_bilateral", "warped_board_left")
    right_primary = image_by_type(compare_images.get(right_id, []), "final_depth_map", "depth_bilateral", "warped_board_left")

    return render_template(
        "compare.html",
        left_run=left_run,
        right_run=right_run,
        left_roi=left_roi,
        right_roi=right_roi,
        left_primary=left_primary,
        right_primary=right_primary,
    )


@app.route("/results/<int:run_id>/edit", methods=["GET", "POST"])
def edit(run_id):
    """검사 기본 정보를 수정합니다."""
    connection = get_db_connection()
    cursor = connection.cursor(dictionary=True)

    if request.method == "POST":
        board_name = request.form["board_name"]
        algorithm_name = request.form["algorithm_name"]
        result_status = request.form["result_status"]
        inspected_at = request.form["inspected_at"]
        note = request.form.get("note", "")

        cursor.execute(
            """
            UPDATE inspection_run
            SET board_name = %s,
                algorithm_name = %s,
                result_status = %s,
                inspected_at = %s,
                note = %s
            WHERE run_id = %s
            """,
            (board_name, algorithm_name, result_status, inspected_at, note, run_id),
        )
        connection.commit()

        cursor.close()
        connection.close()
        return redirect(url_for("detail", run_id=run_id))

    cursor.execute(
        """
        SELECT
            run_id,
            board_name,
            algorithm_name,
            result_status,
            inspected_at,
            note
        FROM inspection_run
        WHERE run_id = %s
        """,
        (run_id,),
    )
    run = cursor.fetchone()

    cursor.close()
    connection.close()

    prepare_run_display(run)
    if run and run.get("inspected_at") is not None:
        run["inspected_at"] = run["inspected_at"].strftime("%Y-%m-%d %H:%M:%S")

    return render_template("edit.html", run=run)


@app.get("/uploads/<path:filename>")
def uploaded_file(filename):
    """이전 버전에서 inspection_web/uploads에 저장된 이미지도 계속 볼 수 있게 둡니다."""
    legacy_upload_root = BASE_DIR / "uploads"
    return send_from_directory(legacy_upload_root, filename)


if __name__ == "__main__":
    app.run(host="127.0.0.1", port=5000, debug=True)
