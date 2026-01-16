#include <iostream>
#include <iomanip>
#include <string>
#include <limits>
#include <cstdlib>
#include <vector>
#include <map>
#include <sstream>
#include <ctime>

#include <mysql_connection.h>
#include <cppconn/driver.h>
#include <cppconn/exception.h>
#include <cppconn/resultset.h>
#include <cppconn/prepared_statement.h>
#include <cppconn/statement.h>

using namespace std;

// ---------------- CONFIG -------------------
const string SERVER = "tcp://127.0.0.1:3306";
const string USERNAME = "root";
const string PASSWORD = "";
const string SCHEMA = "art_inventory_db";

// ---------------- INVENTORY -------------------
struct Item {
    int id;
    string name;
    string supplier;
    int quantity;
    double price;
    double totalSales;
};

vector<Item> inventory;
double totalSales = 0.0;

// Cost price for profit margin calculations
map<string, double> costPriceMap = {
    {"Paper", 0.10},
    {"Pen", 0.50},
    {"Notebook", 1.00}
    // Add more items as needed
};

// ---------------- UTILS -------------------
void pauseScreen() {
    cout << "\nPress Enter to continue...";
    cin.ignore(numeric_limits<streamsize>::max(), '\n');
    cin.get();
}

void clearScreen() {
#ifdef _WIN32
    system("cls");
#else
    system("clear");
#endif
}

// ---------- MySQL ----------
sql::Connection* connectToServerNoSchema() {
    try {
        sql::Driver* driver = get_driver_instance();
        sql::Connection* con = driver->connect(SERVER, USERNAME, PASSWORD);
        return con;
    }
    catch (sql::SQLException& e) {
        cout << "[ERROR] Could not connect to MySQL server: " << e.what() << endl;
        return nullptr;
    }
}

sql::Connection* getDBConnection() {
    try {
        sql::Driver* driver = get_driver_instance();
        sql::Connection* con = driver->connect(SERVER, USERNAME, PASSWORD);
        con->setSchema(SCHEMA);
        return con;
    }
    catch (sql::SQLException& e) {
        cout << "[ERROR] Database connection: " << e.what() << endl;
        return nullptr;
    }
}

// ---------- DB SETUP ----------
bool ensureDatabaseAndTable() {
    sql::Connection* con = connectToServerNoSchema();
    if (!con) return false;
    try {
        sql::Statement* stmt = con->createStatement();
        stmt->execute("CREATE DATABASE IF NOT EXISTS " + SCHEMA + " DEFAULT CHARACTER SET utf8mb4");
        stmt->execute("USE " + SCHEMA);

        stmt->execute(
            "CREATE TABLE IF NOT EXISTS items ("
            "id INT NOT NULL AUTO_INCREMENT PRIMARY KEY,"
            "name VARCHAR(100) NOT NULL UNIQUE,"
            "supplier VARCHAR(100),"
            "quantity INT NOT NULL DEFAULT 0,"
            "price DOUBLE NOT NULL DEFAULT 0,"
            "totalSales DOUBLE NOT NULL DEFAULT 0"
            ") ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;"
        );

        stmt->execute(
            "CREATE TABLE IF NOT EXISTS sales ("
            "id INT NOT NULL AUTO_INCREMENT PRIMARY KEY,"
            "item_name VARCHAR(100),"
            "quantity INT,"
            "price DOUBLE,"
            "sale_date DATETIME DEFAULT CURRENT_TIMESTAMP"
            ") ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;"
        );

        delete stmt;
        delete con;
        return true;
    }
    catch (sql::SQLException& e) {
        cout << "[ERROR] Could not create DB/table: " << e.what() << endl;
        delete con;
        return false;
    }
}

// ---------- LOAD INVENTORY ----------
bool loadInventoryFromDB() {
    sql::Connection* con = getDBConnection();
    if (!con) return false;
    try {
        sql::Statement* stmt = con->createStatement();
        sql::ResultSet* res = stmt->executeQuery(
            "SELECT id, name, supplier, quantity, price, totalSales FROM items ORDER BY id"
        );
        inventory.clear();
        totalSales = 0.0;
        while (res->next()) {
            Item it;
            it.id = res->getInt("id");
            it.name = res->getString("name");
            it.supplier = res->getString("supplier");
            it.quantity = res->getInt("quantity");
            it.price = res->getDouble("price");
            it.totalSales = res->getDouble("totalSales");
            inventory.push_back(it);
            totalSales += it.totalSales;
        }
        delete res;
        delete stmt;
        delete con;
        return true;
    }
    catch (sql::SQLException& e) {
        cout << "[ERROR] loadInventoryFromDB: " << e.what() << endl;
        delete con;
        return false;
    }
}

// ---------- INSERT / UPDATE / DELETE ----------
int insertItemToDB(const Item& it) {
    sql::Connection* con = getDBConnection();
    if (!con) return -1;
    try {
        sql::PreparedStatement* pstmt = con->prepareStatement(
            "INSERT INTO items (name, supplier, quantity, price, totalSales) VALUES (?, ?, ?, ?, ?)"
        );
        pstmt->setString(1, it.name);
        pstmt->setString(2, it.supplier);
        pstmt->setInt(3, it.quantity);
        pstmt->setDouble(4, it.price);
        pstmt->setDouble(5, it.totalSales);
        pstmt->executeUpdate();

        sql::Statement* stmt = con->createStatement();
        sql::ResultSet* res = stmt->executeQuery("SELECT LAST_INSERT_ID() AS id");
        int newId = -1;
        if (res->next()) newId = res->getInt("id");

        delete res;
        delete stmt;
        delete pstmt;
        delete con;
        return newId;
    }
    catch (sql::SQLException& e) {
        cout << "[ERROR] insertItemToDB: " << e.what() << endl;
        delete con;
        return -1;
    }
}

bool updateItemInDB(const Item& it) {
    sql::Connection* con = getDBConnection();
    if (!con) return false;
    try {
        sql::PreparedStatement* pstmt = con->prepareStatement(
            "UPDATE items SET name=?, supplier=?, quantity=?, price=?, totalSales=? WHERE id=?"
        );
        pstmt->setString(1, it.name);
        pstmt->setString(2, it.supplier);
        pstmt->setInt(3, it.quantity);
        pstmt->setDouble(4, it.price);
        pstmt->setDouble(5, it.totalSales);
        pstmt->setInt(6, it.id);
        pstmt->executeUpdate();
        delete pstmt;
        delete con;
        return true;
    }
    catch (sql::SQLException& e) {
        cout << "[ERROR] updateItemInDB: " << e.what() << endl;
        delete con;
        return false;
    }
}

bool deleteItemFromDBAndReset(int id) {
    sql::Connection* con = getDBConnection();
    if (!con) return false;
    try {
        sql::PreparedStatement* pstmt = con->prepareStatement("DELETE FROM items WHERE id=?");
        pstmt->setInt(1, id);
        pstmt->executeUpdate();
        delete pstmt;

        loadInventoryFromDB();

        sql::Statement* stmt = con->createStatement();
        for (size_t i = 0; i < inventory.size(); ++i) {
            int oldId = inventory[i].id;
            int newId = (int)i + 1;
            if (oldId != newId) {
                stmt->execute("UPDATE items SET id = " + to_string(newId) + " WHERE id = " + to_string(oldId));
            }
        }

        stmt->execute("ALTER TABLE items AUTO_INCREMENT = " + to_string(inventory.size() + 1));

        delete stmt;
        delete con;
        return true;
    }
    catch (sql::SQLException& e) {
        cout << "[ERROR] deleteItemFromDBAndReset: " << e.what() << endl;
        delete con;
        return false;
    }
}

// ---------- SALES ----------
void recordSale(const string& itemName, int qty, double price, const string& dateStr) {
    sql::Connection* con = getDBConnection();
    if (!con) return;
    try {
        sql::PreparedStatement* ps = con->prepareStatement(
            "INSERT INTO sales (item_name, quantity, price, sale_date) VALUES (?, ?, ?, ?)"
        );
        ps->setString(1, itemName);
        ps->setInt(2, qty);
        ps->setDouble(3, price);
        ps->setString(4, dateStr);
        ps->executeUpdate();
        delete ps;
        delete con;
    }
    catch (sql::SQLException& e) {
        cout << "[ERROR] recordSale: " << e.what() << endl;
        delete con;
    }
}

int getItemIdByName(const string& name) {
    sql::Connection* con = getDBConnection();
    if (!con) return -1;
    try {
        sql::PreparedStatement* ps = con->prepareStatement("SELECT id FROM items WHERE name=?");
        ps->setString(1, name);
        sql::ResultSet* res = ps->executeQuery();
        int id = -1;
        if (res->next()) id = res->getInt("id");
        delete res;
        delete ps;
        delete con;
        return id;
    }
    catch (sql::SQLException& e) {
        cout << "[ERROR] getItemIdByName: " << e.what() << endl;
        delete con;
        return -1;
    }
}

// ---------------- UI FUNCTIONS -------------------
void addItemUI() {
    Item newItem;
    cin.ignore(numeric_limits<streamsize>::max(), '\n');
    cout << "Enter item name: "; getline(cin, newItem.name);
    cout << "Enter quantity: "; cin >> newItem.quantity;
    cout << "Enter price: "; cin >> newItem.price;
    cin.ignore(numeric_limits<streamsize>::max(), '\n');
    cout << "Enter supplier name: "; getline(cin, newItem.supplier);
    newItem.totalSales = 0.0;

    int existingId = getItemIdByName(newItem.name);
    if (existingId != -1) {
        for (auto& it : inventory) {
            if (it.id == existingId) {
                it.quantity += newItem.quantity;
                it.price = newItem.price;
                it.supplier = newItem.supplier;
                updateItemInDB(it);
                cout << "Item exists. Quantity updated.\n";
                loadInventoryFromDB();
                pauseScreen();
                return;
            }
        }
    }

    int newId = insertItemToDB(newItem);
    if (newId == -1) cout << "Failed to add item to database.\n";
    else {
        newItem.id = newId;
        inventory.push_back(newItem);
        cout << "Item added successfully with ID " << newId << ".\n";
    }
    loadInventoryFromDB();
    pauseScreen();
}

void sellItemUI() {
    if (inventory.empty()) { cout << "No items available.\n"; pauseScreen(); return; }
    cin.ignore(numeric_limits<streamsize>::max(), '\n');
    string name;
    cout << "Enter item name to sell: "; getline(cin, name);

    int index = -1;
    for (size_t i = 0; i < inventory.size(); ++i)
        if (inventory[i].name == name) { index = (int)i; break; }

    if (index == -1) { cout << "Item not found.\n"; pauseScreen(); return; }

    int qty;
    cout << "Enter quantity to sell: "; cin >> qty;
    if (qty <= 0 || qty > inventory[index].quantity) {
        cout << "Invalid quantity.\n"; pauseScreen(); return;
    }

    int day, month, year;
    cout << "Enter sale date (DD MM YYYY): ";
    cin >> day >> month >> year;
    stringstream ss;
    ss << year << "-";
    if (month < 10) ss << "0";
    ss << month << "-";
    if (day < 10) ss << "0";
    ss << day;
    string dateStr = ss.str();

    inventory[index].quantity -= qty;
    double saleAmount = qty * inventory[index].price;
    inventory[index].totalSales += saleAmount;
    totalSales += saleAmount;

    if (!updateItemInDB(inventory[index]))
        cout << "Warning: sale recorded in memory but failed to update DB.\n";
    else {
        recordSale(inventory[index].name, qty, inventory[index].price, dateStr);
        cout << "Sale successful! Total: RM " << fixed << setprecision(2) << saleAmount << endl;
    }

    pauseScreen();
}

void updateItemUI() {
    if (inventory.empty()) { cout << "No items available.\n"; pauseScreen(); return; }

    cout << "Enter item ID to update: ";
    int id; cin >> id;
    cin.ignore(numeric_limits<streamsize>::max(), '\n');

    int index = -1;
    for (size_t i = 0; i < inventory.size(); ++i)
        if (inventory[i].id == id) { index = (int)i; break; }
    if (index == -1) { cout << "Invalid ID.\n"; pauseScreen(); return; }

    Item& it = inventory[index];
    cout << "\nWhat would you like to update?\n1. Item Name\n2. Quantity\n3. Price\n4. Supplier\nEnter choice: ";
    int choice; cin >> choice; cin.ignore(numeric_limits<streamsize>::max(), '\n');

    switch (choice) {
    case 1: cout << "Enter new name: "; getline(cin, it.name); break;
    case 2: cout << "Enter new quantity: "; cin >> it.quantity; break;
    case 3: cout << "Enter new price: "; cin >> it.price; break;
    case 4: cout << "Enter new supplier: "; getline(cin, it.supplier); break;
    default: cout << "Invalid choice.\n"; pauseScreen(); return;
    }

    if (!updateItemInDB(it)) cout << "Failed to update DB.\n";
    else cout << "Item updated successfully.\n";

    loadInventoryFromDB();
    pauseScreen();
}

void removeItemUI() {
    if (inventory.empty()) { cout << "No items available.\n"; pauseScreen(); return; }

    cout << "Enter item ID to remove: ";
    int id; cin >> id; cin.ignore(numeric_limits<streamsize>::max(), '\n');

    if (!deleteItemFromDBAndReset(id)) {
        cout << "Failed to delete item.\n";
        pauseScreen();
        return;
    }

    cout << "Item removed and IDs reset successfully.\n";
    loadInventoryFromDB();
    pauseScreen();
}

void displaySummaryUI() {
    clearScreen();
    cout << "=============================\n INVENTORY SUMMARY \n=============================\n";
    if (inventory.empty()) cout << "No items in inventory.\n";
    else {
        cout << left << setw(5) << "ID" << setw(25) << "Name" << setw(15) << "Qty"
            << setw(12) << "Price(RM)" << setw(20) << "Supplier" << setw(15) << "TotalSales" << setw(15) << "Profit" << endl;
        cout << "-----------------------------------------------------------------------------------------------\n";
        for (const auto& it : inventory) {
            double cost = costPriceMap.count(it.name) ? costPriceMap[it.name] : 0.0;
            double profit = it.totalSales - (cost * (it.totalSales / (it.price > 0 ? it.price : 1)));
            cout << left << setw(5) << it.id << setw(25) << it.name << setw(15) << it.quantity
                << setw(12) << fixed << setprecision(2) << it.price << setw(20) << it.supplier
                << setw(15) << fixed << setprecision(2) << it.totalSales
                << setw(15) << fixed << setprecision(2) << profit << endl;
        }
        cout << "-----------------------------------------------------------------------------------------------\n";
        cout << "Grand Total Sales: RM " << fixed << setprecision(2) << totalSales << endl;
    }
    pauseScreen();
}

// ----------------SEARCH ITEM -------------------
void searchItemUI() {
    cin.ignore(numeric_limits<streamsize>::max(), '\n');
    cout << "Enter item name (or part of name) to search: ";
    string searchName;
    getline(cin, searchName);

    sql::Connection* con = getDBConnection();
    if (!con) {
        cout << "Error: Unable to connect to database for search.\n";
        pauseScreen();
        return;
    }

    try {
        // Using LIKE %...% to find partial matches in the database
        sql::PreparedStatement* pstmt = con->prepareStatement(
            "SELECT * FROM items WHERE name LIKE ?"
        );
        pstmt->setString(1, "%" + searchName + "%");
        sql::ResultSet* res = pstmt->executeQuery();

        // Check if we found anything
        if (!res->next()) {
            cout << "\nNo item found matching \"" << searchName << "\" in the database.\n";
        }
        else {
            cout << "\n Item found in database:\n";
            cout << "-------------------------------------------------------------\n";
            cout << left << setw(5) << "ID" << setw(25) << "Name" << setw(10) << "Qty"
                << setw(15) << "Price(RM)" << setw(20) << "Supplier" << endl;
            cout << "-------------------------------------------------------------\n";

            // We use a do-while loop because the first res->next() was consumed in the if-check
            do {
                cout << left << setw(5) << res->getInt("id")
                    << setw(25) << res->getString("name")
                    << setw(10) << res->getInt("quantity")
                    << setw(15) << fixed << setprecision(2) << res->getDouble("price")
                    << setw(20) << res->getString("supplier") << endl;
            } while (res->next());
            cout << "-------------------------------------------------------------\n";
        }

        delete res;
        delete pstmt;
        delete con;
    }
    catch (sql::SQLException& e) {
        cout << "[ERROR] Search Query Failed: " << e.what() << endl;
        delete con;
    }
    pauseScreen();
}

// ---------------- SALES REPORT MENU -------------------
void salesReportUI() {
    int choice;
    do {
        clearScreen();
        cout << "=============================\n SALES REPORT MENU \n=============================\n";
        cout << "1. Daily Sales Report\n";
        cout << "2. Monthly Sales Report\n";
        cout << "3. Yearly Sales Report \n";
        cout << "4. Average Sales Per Year\n";
        cout << "5. Most & Least Sold Items (Monthly)\n";
        cout << "6. Back to Main Menu\n";
        cout << "=============================\n";
        cout << "Enter choice: ";

        if (!(cin >> choice)) {
            cin.clear();
            cin.ignore(numeric_limits<streamsize>::max(), '\n');
            continue;
        }

        sql::Connection* con = getDBConnection();
        if (!con) { cout << "Failed to connect to DB.\n"; pauseScreen(); continue; }

        switch (choice) {
        case 1: {
            int day, month, year;
            cout << "Enter date (DD MM YYYY): ";
            cin >> day >> month >> year;
            stringstream ss;
            ss << year << "-" << setw(2) << setfill('0') << month << "-" << setw(2) << setfill('0') << day;
            string dateStr = ss.str();

            try {
                sql::PreparedStatement* ps = con->prepareStatement(
                    "SELECT item_name, SUM(quantity) AS qty, SUM(quantity*price) AS total FROM sales WHERE DATE(sale_date)=? GROUP BY item_name"
                );
                ps->setString(1, dateStr);
                sql::ResultSet* res = ps->executeQuery();
                double grandTotal = 0.0, grandProfit = 0.0;
                cout << "\nDaily Sales Report (" << dateStr << ")\n";
                cout << left << setw(25) << "Item" << setw(10) << "Qty" << setw(15) << "Total(RM)" << setw(15) << "Profit(RM)" << endl;
                cout << "-------------------------------------------------------------\n";
                while (res->next()) {
                    string itemName = res->getString("item_name");
                    int qty = res->getInt("qty");
                    double total = res->getDouble("total");
                    double cost = costPriceMap.count(itemName) ? costPriceMap[itemName] * qty : 0;
                    double profit = total - cost;
                    grandTotal += total; grandProfit += profit;
                    cout << left << setw(25) << itemName << setw(10) << qty << setw(15) << fixed << setprecision(2) << total << setw(15) << profit << endl;
                }
                cout << "-------------------------------------------------------------\nTOTAL DAILY SALES : RM " << grandTotal << "\nTOTAL DAILY PROFIT: RM " << grandProfit << endl;
                delete res; delete ps;
            }
            catch (sql::SQLException& e) { cout << "[ERROR] Daily Report: " << e.what() << endl; }
            pauseScreen(); break;
        }
        case 2: {
            int month, year; cout << "Enter month and year (MM YYYY): "; cin >> month >> year;
            try {
                sql::PreparedStatement* ps = con->prepareStatement(
                    "SELECT item_name, SUM(quantity) AS qty, SUM(quantity*price) AS total FROM sales WHERE MONTH(sale_date)=? AND YEAR(sale_date)=? GROUP BY item_name"
                );
                ps->setInt(1, month); ps->setInt(2, year);
                sql::ResultSet* res = ps->executeQuery();
                double grandTotal = 0.0, grandProfit = 0.0;
                cout << "\nMonthly Sales Report (" << month << "/" << year << ")\n";
                cout << left << setw(25) << "Item" << setw(10) << "Qty" << setw(15) << "Total(RM)" << setw(15) << "Profit(RM)" << endl;
                cout << "-------------------------------------------------------------\n";
                while (res->next()) {
                    string itemName = res->getString("item_name");
                    int qty = res->getInt("qty");
                    double total = res->getDouble("total");
                    double cost = costPriceMap.count(itemName) ? costPriceMap[itemName] * qty : 0;
                    double profit = total - cost;
                    grandTotal += total; grandProfit += profit;
                    cout << left << setw(25) << itemName << setw(10) << qty << setw(15) << total << setw(15) << profit << endl;
                }
                cout << "-------------------------------------------------------------\nTOTAL MONTHLY SALES : RM " << grandTotal << "\nTOTAL MONTHLY PROFIT: RM " << grandProfit << endl;
                delete res; delete ps;
            }
            catch (sql::SQLException& e) { cout << "[ERROR] Monthly Report: " << e.what() << endl; }
            pauseScreen(); break;
        }
        case 3: {
            // UPDATED: Yearly Sales Report now shows Month as well
            int year; cout << "Enter year (YYYY): "; cin >> year;
            try {
                sql::PreparedStatement* ps = con->prepareStatement(
                    "SELECT MONTH(sale_date) AS month, item_name, SUM(quantity) AS qty, SUM(quantity*price) AS total "
                    "FROM sales WHERE YEAR(sale_date)=? "
                    "GROUP BY MONTH(sale_date), item_name "
                    "ORDER BY MONTH(sale_date) ASC, item_name ASC"
                );
                ps->setInt(1, year);
                sql::ResultSet* res = ps->executeQuery();
                double grandTotal = 0.0, grandProfit = 0.0;
                cout << "\nYearly Sales Report (" << year << ")\n";
                cout << left << setw(8) << "Month" << setw(25) << "Item" << setw(10) << "Qty" << setw(15) << "Total(RM)" << setw(15) << "Profit(RM)" << endl;
                cout << "----------------------------------------------------------------------------\n";
                while (res->next()) {
                    int monthNum = res->getInt("month");
                    string itemName = res->getString("item_name");
                    int qty = res->getInt("qty");
                    double total = res->getDouble("total");
                    double cost = costPriceMap.count(itemName) ? costPriceMap[itemName] * qty : 0;
                    double profit = total - cost;
                    grandTotal += total; grandProfit += profit;
                    cout << left << setw(8) << monthNum << setw(25) << itemName << setw(10) << qty << setw(15) << total << setw(15) << profit << endl;
                }
                cout << "----------------------------------------------------------------------------\nTOTAL YEARLY SALES : RM " << grandTotal << "\nTOTAL YEARLY PROFIT: RM " << grandProfit << endl;
                delete res; delete ps;
            }
            catch (sql::SQLException& e) { cout << "[ERROR] Yearly Report: " << e.what() << endl; }
            pauseScreen(); break;
        }
        case 4: {
            try {
                sql::Statement* stmt = con->createStatement();
                sql::ResultSet* res = stmt->executeQuery("SELECT YEAR(sale_date) AS yr, SUM(quantity*price) AS total FROM sales GROUP BY YEAR(sale_date)");
                cout << "\nAverage Sales Per Year:\n";
                cout << left << setw(10) << "Year" << setw(15) << "Total(RM)" << setw(15) << "Average(RM)" << endl;
                cout << "--------------------------------------\n";
                while (res->next()) {
                    int yr = res->getInt("yr"); double total = res->getDouble("total");
                    sql::PreparedStatement* ps = con->prepareStatement("SELECT COUNT(DISTINCT MONTH(sale_date)) AS months FROM sales WHERE YEAR(sale_date)=?");
                    ps->setInt(1, yr); sql::ResultSet* res2 = ps->executeQuery();
                    int months = 1; if (res2->next()) months = res2->getInt("months");
                    cout << left << setw(10) << yr << setw(15) << total << setw(15) << (total / months) << endl;
                    delete res2; delete ps;
                }
                delete res; delete stmt;
            }
            catch (sql::SQLException& e) { cout << "[ERROR] Average: " << e.what() << endl; }
            pauseScreen(); break;
        }
        case 5: {
            int month, year; cout << "Enter month and year (MM YYYY): "; cin >> month >> year;
            try {
                sql::PreparedStatement* ps = con->prepareStatement("SELECT item_name, SUM(quantity) AS qty FROM sales WHERE MONTH(sale_date)=? AND YEAR(sale_date)=? GROUP BY item_name ORDER BY qty DESC");
                ps->setInt(1, month); ps->setInt(2, year);
                sql::ResultSet* res = ps->executeQuery();
                vector<pair<string, int>> items;
                while (res->next()) items.push_back({ res->getString("item_name"), res->getInt("qty") });
                if (!items.empty()) {
                    cout << "\nMost Sold Item: " << items.front().first << " (" << items.front().second << " units)\n";
                    cout << "Least Sold Item: " << items.back().first << " (" << items.back().second << " units)\n";
                }
                else cout << "No sales data.\n";
                delete res; delete ps;
            }
            catch (sql::SQLException& e) { cout << "[ERROR] Most/Least: " << e.what() << endl; }
            pauseScreen(); break;
        }
        case 6: break;
        default: cout << "Invalid choice!\n"; pauseScreen(); break;
        }
        delete con;
    } while (choice != 6);
}

// ---------------- MAIN -------------------
int main() {
    cout << "Starting program. Ensuring database/table exist..." << endl;
    if (!ensureDatabaseAndTable()) {
        cout << "Database setup failed. Make sure MySQL (XAMPP) is running and credentials are correct.\n";
        pauseScreen();
        return 1;
    }

    if (!loadInventoryFromDB())
        cout << "Warning: failed to load inventory from DB (but DB exists).\n";
    else
        cout << "Loaded " << inventory.size() << " items from database.\n";

    pauseScreen();

    int choice;
    do {
        clearScreen();
        cout << "=============================\n";
        cout << " ART SUPPLIES INVENTORY \n";
        cout << "=============================\n";
        cout << "1. Add Item\n";
        cout << "2. Sell Item\n";
        cout << "3. Update Item\n";
        cout << "4. Remove Item\n";
        cout << "5. Display Summary\n";
        cout << "6. Search Item\n"; 
        cout << "7. Sales Report Menu\n";
        cout << "8. Exit\n";
        cout << "=============================\n";
        cout << "Enter choice: ";
        cin >> choice;

        switch (choice) {
        case 1: addItemUI(); break;
        case 2: sellItemUI(); break;
        case 3: updateItemUI(); break;
        case 4: removeItemUI(); break;
        case 5: displaySummaryUI(); break;
        case 6: searchItemUI(); break;
        case 7: salesReportUI(); break;
        case 8: cout << "Exiting program...\n"; break;
        default: cout << "Invalid choice!\n"; pauseScreen(); break;
        }
    } while (choice != 8);

    return 0;
}