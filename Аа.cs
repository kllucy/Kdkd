using System;
using System.Data;
using Microsoft.Data.Sqlite;

namespace AdoNetLab
{
    class Program
    {
        static void Main(string[] args)
        {
            string connectionString = "Data Source=store.db";

            // ============================================
            // 1. Создаём структуру таблиц в SQLite (пустые)
            // ============================================
            using (var connection = new SqliteConnection(connectionString))
            {
                connection.Open();
                var cmd = connection.CreateCommand();

                cmd.CommandText = @"
                    DROP TABLE IF EXISTS Products;
                    DROP TABLE IF EXISTS Categories;

                    CREATE TABLE Categories (
                        Id INTEGER PRIMARY KEY AUTOINCREMENT,
                        Name TEXT NOT NULL
                    );

                    CREATE TABLE Products (
                        Id INTEGER PRIMARY KEY AUTOINCREMENT,
                        Title TEXT NOT NULL,
                        Price DECIMAL(10,2) NOT NULL,
                        CategoryId INTEGER NOT NULL,
                        FOREIGN KEY (CategoryId) REFERENCES Categories(Id)
                    );
                ";
                cmd.ExecuteNonQuery();
            }

            // ============================================
            // 2. Создаём DataSet и таблицы ВРУЧНУЮ (как на скриншоте)
            // ============================================
            DataSet dataSet = new DataSet("StoreDB");

            // ---------- Categories ----------
            DataTable categories = new DataTable("Categories");

            var catId = new DataColumn("Id", typeof(int))
            {
                AutoIncrement = true,
                AutoIncrementSeed = 1,
                AutoIncrementStep = 1
            };
            categories.Columns.Add(catId);

            var catName = new DataColumn("Name", typeof(string))
            {
                Unique = true,
                AllowDBNull = false
            };
            categories.Columns.Add(catName);

            categories.PrimaryKey = new[] { catId };
            dataSet.Tables.Add(categories);

            // ---------- Products ----------
            DataTable products = new DataTable("Products");

            var prodId = new DataColumn("Id", typeof(int))
            {
                AutoIncrement = true,
                AutoIncrementSeed = 1,
                AutoIncrementStep = 1
            };
            products.Columns.Add(prodId);

            var prodTitle = new DataColumn("Title", typeof(string))
            {
                AllowDBNull = false
            };
            products.Columns.Add(prodTitle);

            var prodPrice = new DataColumn("Price", typeof(decimal))
            {
                AllowDBNull = false
            };
            products.Columns.Add(prodPrice);

            var prodCategoryId = new DataColumn("CategoryId", typeof(int))
            {
                AllowDBNull = false
            };
            products.Columns.Add(prodCategoryId);

            products.PrimaryKey = new[] { prodId };
            dataSet.Tables.Add(products);

            // Связь
            dataSet.Relations.Add(
                "FK_Products_Categories",
                categories.Columns["Id"],
                products.Columns["CategoryId"]
            );

            // ============================================
            // 3. Добавляем данные ТОЛЬКО через Rows.Add (как на скриншоте)
            // ============================================
            Console.WriteLine("=== Добавляем данные в память ===");

            // Categories
            categories.Rows.Add(null, "Электроника");
            categories.Rows.Add(null, "Одежда");
            categories.Rows.Add(null, "Книги");

            // Products
            products.Rows.Add(null, "Смартфон", 25000m, 1);
            products.Rows.Add(null, "Ноутбук", 75000m, 1);
            products.Rows.Add(null, "Футболка", 1200m, 2);
            products.Rows.Add(null, "Джинсы", 3500m, 2);
            products.Rows.Add(null, "C# для начинающих", 890m, 3);

            Console.WriteLine("\nCategories:");
            PrintTable(categories);

            Console.WriteLine("\nProducts:");
            PrintTable(products);

            // ============================================
            // 3.1 Дополнительные операции в памяти
            // ============================================

            // Добавление ещё одного товара
            products.Rows.Add(null, "Наушники", 4500m, 1);
            Console.WriteLine("\nДобавили Наушники");

            // Редактирование
            DataRow editRow = products.Rows.Find(1);
            if (editRow != null)
            {
                editRow["Price"] = 22990m;
                Console.WriteLine($"Изменили цену Смартфона → RowState = {editRow.RowState}");
            }

            // Удаление
            DataRow deleteRow = products.Rows.Find(3);
            if (deleteRow != null)
            {
                deleteRow.Delete();
                Console.WriteLine($"Пометили Футболку на удаление → RowState = {deleteRow.RowState}");
            }

            // Фильтрация
            DataView view = new DataView(products);
            view.RowFilter = "Price > 1000";
            view.RowStateFilter = DataViewRowState.CurrentRows;

            Console.WriteLine("\nТовары дороже 1000 руб.:");
            foreach (DataRowView rv in view)
            {
                Console.WriteLine($"  {rv["Title"]} - {rv["Price"]} руб.");
            }

            // Сумма
            object total = products.Compute("SUM(Price)", "");
            Console.WriteLine($"\nОбщая стоимость: {total} руб.");

            // ============================================
            // 4. Синхронизация с базой данных
            // ============================================
            using (var connection = new SqliteConnection(connectionString))
            {
                connection.Open();

                // --- Categories ---
                var categoriesAdapter = new SqliteDataAdapter();
                categoriesAdapter.SelectCommand = new SqliteCommand("SELECT * FROM Categories", connection);

                categoriesAdapter.InsertCommand = connection.CreateCommand();
                categoriesAdapter.InsertCommand.CommandText = @"
                    INSERT INTO Categories (Name) VALUES (@Name);
                    SELECT last_insert_rowid();";
                categoriesAdapter.InsertCommand.Parameters.Add("@Name", SqliteType.Text, 50, "Name");
                categoriesAdapter.InsertCommand.UpdatedRowSource = UpdateRowSource.FirstReturnedRecord;

                // --- Products ---
                var productsAdapter = new SqliteDataAdapter();
                productsAdapter.SelectCommand = new SqliteCommand("SELECT * FROM Products", connection);

                // INSERT
                productsAdapter.InsertCommand = connection.CreateCommand();
                productsAdapter.InsertCommand.CommandText = @"
                    INSERT INTO Products (Title, Price, CategoryId)
                    VALUES (@Title, @Price, @CategoryId);
                    SELECT last_insert_rowid();";
                productsAdapter.InsertCommand.Parameters.Add("@Title", SqliteType.Text, 100, "Title");
                productsAdapter.InsertCommand.Parameters.Add("@Price", SqliteType.Real, 0, "Price");
                productsAdapter.InsertCommand.Parameters.Add("@CategoryId", SqliteType.Integer, 0, "CategoryId");
                productsAdapter.InsertCommand.UpdatedRowSource = UpdateRowSource.FirstReturnedRecord;

                // UPDATE
                productsAdapter.UpdateCommand = connection.CreateCommand();
                productsAdapter.UpdateCommand.CommandText = @"
                    UPDATE Products 
                    SET Title = @Title, Price = @Price, CategoryId = @CategoryId
                    WHERE Id = @Id";
                productsAdapter.UpdateCommand.Parameters.Add("@Title", SqliteType.Text, 100, "Title");
                productsAdapter.UpdateCommand.Parameters.Add("@Price", SqliteType.Real, 0, "Price");
                productsAdapter.UpdateCommand.Parameters.Add("@CategoryId", SqliteType.Integer, 0, "CategoryId");
                productsAdapter.UpdateCommand.Parameters.Add("@Id", SqliteType.Integer, 0, "Id");

                // DELETE
                productsAdapter.DeleteCommand = connection.CreateCommand();
                productsAdapter.DeleteCommand.CommandText = "DELETE FROM Products WHERE Id = @Id";
                productsAdapter.DeleteCommand.Parameters.Add("@Id", SqliteType.Integer, 0, "Id");

                // Сначала Categories, потом Products (из-за внешнего ключа)
                int catAffected = categoriesAdapter.Update(dataSet, "Categories");
                int prodAffected = productsAdapter.Update(dataSet, "Products");

                Console.WriteLine($"\n=== 4. Отправлено в БД ===");
                Console.WriteLine($"Categories: {catAffected} строк");
                Console.WriteLine($"Products: {prodAffected} строк");
            }

            // ============================================
            // Проверка через SQL
            // ============================================
            Console.WriteLine("\n=== Реальное содержимое БД ===");
            using (var connection = new SqliteConnection(connectionString))
            {
                connection.Open();
                var cmd = connection.CreateCommand();

                Console.WriteLine("\nCategories:");
                cmd.CommandText = "SELECT * FROM Categories";
                using (var reader = cmd.ExecuteReader())
                {
                    while (reader.Read())
                        Console.WriteLine($"{reader.GetInt32(0)} | {reader.GetString(1)}");
                }

                Console.WriteLine("\nProducts:");
                cmd.CommandText = "SELECT * FROM Products";
                using (var reader = cmd.ExecuteReader())
                {
                    while (reader.Read())
                        Console.WriteLine($"{reader.GetInt32(0)} | {reader.GetString(1)} | {reader.GetDecimal(2)} | {reader.GetInt32(3)}");
                }
            }

            Console.WriteLine("\nГотово. Нажми любую клавишу...");
            Console.ReadKey();
        }

        static void PrintTable(DataTable table)
        {
            foreach (DataRow row in table.Rows)
            {
                if (row.RowState == DataRowState.Deleted)
                {
                    Console.WriteLine($"[DELETED]");
                    continue;
                }

                foreach (DataColumn col in table.Columns)
                {
                    Console.Write($"{row[col]} | ");
                }
                Console.WriteLine($"({row.RowState})");
            }
        }
    }
} 
